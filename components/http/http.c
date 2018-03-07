#include "lwip/err.h"
#include "lwip/sockets.h"
#include "lwip/sys.h"
#include "lwip/netdb.h"
#include "lwip/dns.h"
#include <fcntl.h>

#include "helper.h"
#include "http.h"


// HTTP HEADERS TEMPLATES
static const char HTTP_TYPE[]	= "POST";
static const char HTTP_PROTO[] 	= "HTTP/1.1";
static const char HTTP_HOST[]	= "Host:";
static const char HTTP_UA[] 	= "User-Agent: esp32";
static const char HTTP_ACCEPT[] = "Accept: */*";
static const char HTTP_CACHE[]	= "Cache-Control: no-cache";
static const char HTTP_CLEN[] 	= "Content-Length:";	// mandatory for CGI
static const char HTTP_CTYPEM[] = "Content-Type: multipart/form-data; boundary=";
static const char HTTP_CBOUND[] = "----------------------------31063722920652";	// arbitrary, up to 70 symbols, mandatory '--' at start
static const char HTTP_CDISP_CNAME[] 	= "Content-Disposition: form-data; name=\"file_data\"; filename=";
static const char HTTP_CTYPET[]			= "Content-Type: text/plain";


#define HTTP_REQUEST_MAX 	2048
#define FILE_READ_CHUNK_MAX 512		// should be less 1500 cause of TCP MTU

// Address info template
char HTTP_REQUEST[HTTP_REQUEST_MAX];
char chunkbuffer[FILE_READ_CHUNK_MAX];
char filename[64];

// DNS - Address info template
const struct addrinfo hints = {
	.ai_family = AF_INET,
	.ai_socktype = SOCK_STREAM,
};



bool HTTP_SendTextFile(char* domain, char* upload_route, char* port, FILE_STRUCT* sending_file) {
	struct addrinfo *res;
	struct in_addr *addr;
	struct timeval receiving_timeout;

	// Resolve IP address for connection
	int err = getaddrinfo(domain, port, &hints, &res);
	if(err != 0 || res == NULL) {
		systemlog_error("DNS lookup failed, err=[%d] res=[%p]!", err, res);
		vTaskDelay(1000 / portTICK_PERIOD_MS);
		return false;
	}
	addr = &((struct sockaddr_in *)res->ai_addr)->sin_addr;
	systemlog("DNS lookup succeeded, IP is [%s] ...\n", inet_ntoa(*addr));
	// Note: inet_ntoa is non-reentrant, look at ipaddr_ntoa_r for "real" code
	// Allocate socket for TCP transmission
	int socketfd = 0;
	socketfd = socket(res->ai_family, res->ai_socktype, 0);
	if(socketfd < 0) {
		systemlog_error("Failed to allocate socket!");
		freeaddrinfo(res);
		vTaskDelay(1000 / portTICK_PERIOD_MS);
		return false;
	}
	if( connect(socketfd, res->ai_addr, res->ai_addrlen) != 0 ) {
		systemlog_error("Socket connect failed errno=%d", errno);
		close(socketfd);
		freeaddrinfo(res);
		vTaskDelay(4000 / portTICK_PERIOD_MS);
		return false;
	}

	sd_extract_filename(sending_file->path, filename);
	sending_file->stream = sd_file_open(sending_file->path, "r");	// read mode
	if( sending_file->stream == NULL ) return false;

	// Count variables
	size_t freadlen = 0;// read length from file
	int bytes_recv = 0;	// read length from socket
	int wlen = 0;		// written length to socket
	int rlen = 0;		// read lentgh from socket
	int64_t HTTP_TOTAL_CONTENT_LENGTH = 0;// total length of HTTP request content's part

	// Form a HTTP request
	// Content-Length must be calculated before assembling the query into request string
	HTTP_TOTAL_CONTENT_LENGTH =
		strlen("--") + strlen(HTTP_CBOUND) + 2/*CLRF*/ +
		strlen(HTTP_CDISP_CNAME) + 1/*quote*/ + strlen(filename) + 1/*quote*/ + 2/*CLRF*/ +
		strlen(HTTP_CTYPET) + 2/*CLRF*/ +
		2/*CLRF*/ +
		sd_file_size_stream(sending_file->stream) + 2/*CLRF*/ +
		strlen("--") + strlen(HTTP_CBOUND) + strlen("--") + 2/*CLRF*/;

	// Compose the headers for HTTP request (POST-request with a multipart-form upload)
	if( strstr(port, "80") != NULL ) {	// if passed port is default one
		wlen += snprintf(HTTP_REQUEST + wlen, sizeof(HTTP_REQUEST) - wlen, "%s http://%s%s %s\r\n", HTTP_TYPE, domain, upload_route, HTTP_PROTO);
		wlen += snprintf(HTTP_REQUEST + wlen, sizeof(HTTP_REQUEST) - wlen, "%s %s\r\n", HTTP_HOST, domain);
	} else {	// if port is other than 80
		wlen += snprintf(HTTP_REQUEST + wlen, sizeof(HTTP_REQUEST) - wlen, "%s http://%s:%s%s %s\r\n", HTTP_TYPE, domain, port, upload_route, HTTP_PROTO);
		wlen += snprintf(HTTP_REQUEST + wlen, sizeof(HTTP_REQUEST) - wlen, "%s %s:%s\r\n", HTTP_HOST, domain, port);
	}
	wlen += snprintf(HTTP_REQUEST + wlen, sizeof(HTTP_REQUEST) - wlen, "%s\r\n", HTTP_UA);
	wlen += snprintf(HTTP_REQUEST + wlen, sizeof(HTTP_REQUEST) - wlen, "%s\r\n", HTTP_ACCEPT);
	wlen += snprintf(HTTP_REQUEST + wlen, sizeof(HTTP_REQUEST) - wlen, "%s %lld\r\n", HTTP_CLEN, HTTP_TOTAL_CONTENT_LENGTH);
	wlen += snprintf(HTTP_REQUEST + wlen, sizeof(HTTP_REQUEST) - wlen, "%s%s\r\n", HTTP_CTYPEM, HTTP_CBOUND);
	wlen += snprintf(HTTP_REQUEST + wlen, sizeof(HTTP_REQUEST) - wlen, "\r\n");

	wlen += snprintf(HTTP_REQUEST + wlen, sizeof(HTTP_REQUEST) - wlen, "--%s\r\n", HTTP_CBOUND);
	wlen += snprintf(HTTP_REQUEST + wlen, sizeof(HTTP_REQUEST) - wlen, "%s\"%s\"\r\n", HTTP_CDISP_CNAME, filename);
	wlen += snprintf(HTTP_REQUEST + wlen, sizeof(HTTP_REQUEST) - wlen, "%s\r\n", HTTP_CTYPET);
	wlen += snprintf(HTTP_REQUEST + wlen, sizeof(HTTP_REQUEST) - wlen, "\r\n");

	// Send headers
	if( write(socketfd, HTTP_REQUEST, strlen(HTTP_REQUEST)) < 0 ) {
		systemlog_error("Headers send via socket failed!");
		close(socketfd);
		vTaskDelay(3000 / portTICK_PERIOD_MS);
		return false;
	}
	// Push file contents into socket stream by chunks
	while(true) {
	    freadlen = fread(chunkbuffer, 1, sizeof(chunkbuffer), sending_file->stream);
	    if (freadlen < 1) {
	        if (!feof(sending_file->stream)) systemlog_error("Unexpected end of file reading!");
	        break;
	    }
		vTaskDelay(2 / portTICK_PERIOD_MS);
	    if( write(socketfd, chunkbuffer, freadlen) < 0 ) {
			systemlog_error("File part send via socket failed!");
			sd_file_close(sending_file->stream);
			close(socketfd);
			vTaskDelay(3000 / portTICK_PERIOD_MS);
			return false;
		}
	}
	sd_file_close(sending_file->stream);

    // Send contents of file
	snprintf(HTTP_REQUEST, sizeof(HTTP_REQUEST), "\r\n--%s--\r\n", HTTP_CBOUND);	// '--' is mandatory for starting and ending
	if( write(socketfd, HTTP_REQUEST, strlen(HTTP_REQUEST)) < 0 ) {
		systemlog_error("Content send via socket failed!");
		close(socketfd);
		vTaskDelay(3000 / portTICK_PERIOD_MS);
		return false;
	}

	receiving_timeout.tv_sec = 5;
	receiving_timeout.tv_usec = 0;
	if( setsockopt(socketfd, SOL_SOCKET, SO_RCVTIMEO, &receiving_timeout, sizeof(receiving_timeout)) < 0 ) {
		systemlog_error("Failed to set socket receiving timeout!");
		close(socketfd);
		vTaskDelay(4000 / portTICK_PERIOD_MS);
		return false;
	}

	// Read HTTP response
	bzero(chunkbuffer, sizeof(chunkbuffer));		// fill buffer string with zeroes
    while (bytes_recv < sizeof(chunkbuffer)-1 ) {	// sizeof-1 is because string should be with 0 at last char
        rlen = read(socketfd, chunkbuffer + bytes_recv, sizeof(chunkbuffer)-1 - bytes_recv);
        if (rlen < 1) break;
        bytes_recv += rlen;
    }
	systemlog("Response is:\n%s", chunkbuffer);
	close(socketfd);

	systemlog_success("Done reading from socket ... Last read return=[%d] errno=[%d]\r\n", rlen, errno);
	return (strstr(chunkbuffer, "file received") != NULL);	// file received or not
}
