#include "lwip/err.h"
#include "lwip/sockets.h"
#include "lwip/sys.h"
#include "lwip/netdb.h"
#include "lwip/dns.h"

#include "helper.h"
#include "http.h"


#define WEB_DOMAIN "cheburakha.ru"
#define WEB_FULL_URL "http://cheburakha.ru/"
#define RECEIVE_BUFFER_SIZE 128

// HTTP HEADERS TEMPLATES
static const char HTTP_TYPE[]	= "POST";
static const char HTTP_PROTO[] 	= "HTTP/1.0";
static const char HTTP_HOST[]	= "Host:";
static const char HTTP_UA[] 	= "User-Agent: esp-idf/1.0 esp32";
static const char HTTP_CACHE[]	= "Cache-Control: no-cache";
static const char HTTP_CLEN[] 	= "Content-Length:";	// mandatory for CGI
static const char HTTP_CTYPEM[] = "Content-Type: multipart/form-data; boundary=";
static const char HTTP_CBOUND[] = "----------------------------31063722920652";	// arbitrary, up to 70 symbols, mandatory '--' at start
static const char HTTP_CDISP[]	= "Content-Disposition: form-data;";
static const char HTTP_CNAME[]	= "name=\"file1\";";
static const char HTTP_CFNAME[]	= "filename=";
static const char HTTP_CTYPET[]	= "Content-Type: text/plain";

// Address info template
const struct addrinfo hints = {
	.ai_family = AF_INET,
	.ai_socktype = SOCK_STREAM,
};


static const char *GET_REQUEST = "GET " WEB_FULL_URL " HTTP/1.0\r\n"
	"Host: "WEB_DOMAIN"\r\n"
	"User-Agent: esp-idf/1.0 esp32\r\n"
	"\r\n";

static const char *POST_REQUEST = "POST " WEB_FULL_URL " HTTP/1.0\r\n"
	"Host: "WEB_DOMAIN"\r\n"
	"User-Agent: esp-idf/1.0 esp32\r\n"
	"name1=wololo1&name2=wololo2\r\n"
	"\r\n";


void sendTextFileViaHTTP(char* address, char* port, FILE_STRUCT* sended_file) {
	struct addrinfo *res;
	struct in_addr *addr;
	struct timeval receiving_timeout;

	int sock, r;
	int wlen = 0;	// written length to socket
	char recv_buf[RECEIVE_BUFFER_SIZE];
	// Resolve IP address for connection
	int err = getaddrinfo(address, port, &hints, &res);
	if(err != 0 || res == NULL) {
		systemlog_error("DNS lookup failed, err=[%d] res=[%p]!", err, res);
		vTaskDelay(1000 / portTICK_PERIOD_MS);
		return;
	}
	addr = &((struct sockaddr_in *)res->ai_addr)->sin_addr;
	systemlog("DNS lookup succeeded, IP is [%s] ...\n", inet_ntoa(*addr));
	// Note: inet_ntoa is non-reentrant, look at ipaddr_ntoa_r for "real" code
	// Allocate socket for TCP transmission
	sock = socket(res->ai_family, res->ai_socktype, 0);
	if(sock < 0) {
		systemlog_error("Failed to allocate socket!");
		freeaddrinfo(res);
		vTaskDelay(1000 / portTICK_PERIOD_MS);
		return;
	}
	printf("Socket allocated ... \n");
	if( connect(sock, res->ai_addr, res->ai_addrlen) != 0 ) {
		printf("... socket connect failed errno=%d\n", errno);
		close(sock);
		freeaddrinfo(res);
		vTaskDelay(4000 / portTICK_PERIOD_MS);
		return;
	}
	freeaddrinfo(res);
	systemlog("Socket connected ...\n");

	// Form a HTTP request
	// Content-Length must be calculated before assembling the query into request string
	int HTTP_TOTAL_CONTENT_LENGTH =
		strlen(HTTP_CBOUND) + strlen("\r\n") +
		strlen(HTTP_CDISP) + strlen(" ") + strlen(HTTP_CNAME) + strlen(" ") + strlen(HTTP_CFNAME) + strlen("\"") + strlen(sended_file->name) + strlen("\"") + strlen("\r\n") +
		strlen(HTTP_CTYPET) + strlen("\r\n") +
		strlen("\r\n") +
		sd_file_size_fp(sended_file->path) + strlen("\r\n") +
		strlen(HTTP_CBOUND) + strlen("--\r\n");
	// Compose the headers for HTTP request (POST-request with a multipart-form upload)
	char HTTP_REQUEST[2000];
	wlen += snprintf(HTTP_REQUEST + wlen, sizeof(HTTP_REQUEST) - wlen, "%s http://%s/ %s\r\n", HTTP_TYPE, address, HTTP_PROTO);
	wlen += snprintf(HTTP_REQUEST + wlen, sizeof(HTTP_REQUEST) - wlen, "%s %s\r\n", HTTP_HOST, address);
	wlen += snprintf(HTTP_REQUEST + wlen, sizeof(HTTP_REQUEST) - wlen, "%s\r\n", HTTP_UA);
	wlen += snprintf(HTTP_REQUEST + wlen, sizeof(HTTP_REQUEST) - wlen, "%s\r\n", HTTP_CACHE);
	wlen += snprintf(HTTP_REQUEST + wlen, sizeof(HTTP_REQUEST) - wlen, "%s %d\r\n", HTTP_CLEN, HTTP_TOTAL_CONTENT_LENGTH);
	wlen += snprintf(HTTP_REQUEST + wlen, sizeof(HTTP_REQUEST) - wlen, "%s%s\r\n", HTTP_CTYPEM, HTTP_CBOUND);
	wlen += snprintf(HTTP_REQUEST + wlen, sizeof(HTTP_REQUEST) - wlen, "\r\n");

	wlen += snprintf(HTTP_REQUEST + wlen, sizeof(HTTP_REQUEST) - wlen, "%s\r\n", HTTP_CBOUND);
	wlen += snprintf(HTTP_REQUEST + wlen, sizeof(HTTP_REQUEST) - wlen, "%s %s %s\"%s\"\r\n", HTTP_CDISP, HTTP_CNAME, HTTP_CFNAME, sended_file->name);
	wlen += snprintf(HTTP_REQUEST + wlen, sizeof(HTTP_REQUEST) - wlen, "%s\r\n", HTTP_CTYPET);
	wlen += snprintf(HTTP_REQUEST + wlen, sizeof(HTTP_REQUEST) - wlen, "\r\n");
	// Send headers
	if( write(sock, HTTP_REQUEST, strlen(HTTP_REQUEST)) < 0 ) {
		systemlog_error("Headers send via socket failed!");
		close(sock);
		vTaskDelay(3000 / portTICK_PERIOD_MS);
		return;
	}
	systemlog("Headers send via socket success ...\n");

	char buffer[512];
	size_t freadlen;
	sended_file->stream = sd_file_open(sended_file->path, "r");	// read mode
	if(sended_file->stream) {
		while (true) {
		    freadlen = fread(buffer, 1, sizeof(buffer), sended_file->stream);
		    if (freadlen < 1) {
		        if (!feof(sended_file->stream)) systemlog_error("Unexpected end of file reading!");
		        break;
		    }
		    if( write(sock, buffer, freadlen) < 0 ) {
				systemlog_error("File part send via socket failed!");
				close(sock);
				vTaskDelay(3000 / portTICK_PERIOD_MS);
				return;
			}
		}
		sd_file_close(sended_file->stream);
	}

    // Send contents of file
	snprintf(HTTP_REQUEST, sizeof(HTTP_REQUEST), "\r\n%s--\r\n", HTTP_CBOUND);	// '--' is mandatory for ending
	if( write(sock, HTTP_REQUEST, strlen(HTTP_REQUEST)) < 0 ) {
		systemlog_error("Content send via socket failed!");
		close(sock);
		vTaskDelay(3000 / portTICK_PERIOD_MS);
		return;
	}
	systemlog("Ending send via socket success ...\n");

	receiving_timeout.tv_sec = 5;
	receiving_timeout.tv_usec = 0;
	if( setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &receiving_timeout, sizeof(receiving_timeout)) < 0 ) {
		systemlog_error("Failed to set socket receiving timeout!");
		close(sock);
		vTaskDelay(4000 / portTICK_PERIOD_MS);
		return;
	}
	systemlog("Socket receiving timeout setting success ...\n");

	// Read HTTP response
	do {
		bzero(recv_buf, sizeof(recv_buf));
		r = read(sock, recv_buf, sizeof(recv_buf)-1);
		// for(int i = 0; i < r; i++) putchar(recv_buf[i]);
		// printf("\r\n");
	} while(r > 0);
	close(sock);
	systemlog_success("Done reading from socket ... Last read return=[%d] errno=[%d]\r\n", r, errno);
}
