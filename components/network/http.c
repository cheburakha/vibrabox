#include "lwip/err.h"
#include "lwip/sockets.h"
#include "lwip/sys.h"
#include "lwip/dns.h"
#include <fcntl.h>
#include <sys/types.h>
#include <sys/socket.h>

#include <netdb.h>

#include "helper.h"
#include "http.h"


// HTTP HEADER TEMPLATES
static const char HTTP_TYPE[]	= "POST";
static const char HTTP_PROTO[] 	= "HTTP/1.0";
static const char HTTP_CONN[]	= "Connection: close";
static const char HTTP_HOST[]	= "Host:";
static const char HTTP_UA[] 	= "User-Agent: esp32";
static const char HTTP_ACCEPT[] = "Accept: */*";
static const char HTTP_CACHE[]	= "Cache-Control: no-cache";
static const char HTTP_CLEN[] 	= "Content-Length:";	// mandatory for CGI
static const char HTTP_CTYPEM[] = "Content-Type: multipart/form-data; boundary=";
static const char HTTP_CBOUND[] = "----------------31063722920652";	// arbitrary, up to 70 symbols, mandatory '--' at start
static const char HTTP_CDISP_CNAME[] = "Content-Disposition: form-data; name=\"file_data\"; filename=";
static const char HTTP_CTYPET[]		 = "Content-Type: text/plain";


// Template for sockets address info
static const struct addrinfo hints = {
	.ai_family = AF_INET,		// ipv4 domain socket
	.ai_socktype = SOCK_STREAM,	// TCP serial socket, guarantees order of deliverance
};


typedef struct {
	int fd;
	int flags;
	fd_set readset, writeset, excepset;	// flags sets that used for socket I/O state readiness
	struct timeval timeout;
	struct addrinfo* resolved_server;	// resolved ip from DNS address
} TCP_CLIENT_S;

static TCP_CLIENT_S HTTP_CLIENT;
static char HTTP_REQUEST[1400];	// should be less 1500 cause of TCP MTU, whoops
#define etalon_read_delay_ms 5
#define etalon_write_delay_ms 3
#define TIMEOUT_SECONDS 180

//
void clientClear(TCP_CLIENT_S* client_obj) {
	memset( client_obj, 0, sizeof(TCP_CLIENT_S) );
}

// Set socket file descriptor's blocking state (on/off)
bool clientSetUnblocking(TCP_CLIENT_S* client_obj, bool unblock) {
	client_obj->flags = fcntl(client_obj->fd, F_GETFL, 0);
	assert(client_obj->flags != -1);
	bool isset = (fcntl(
		client_obj->fd,
		F_SETFL,
		unblock ? (client_obj->flags | O_NONBLOCK) : (client_obj->flags & ~O_NONBLOCK)
	) != -1);
	if(!isset) {
		systemlog_error("Non-blocking mode setting failed!");
		perror("fcntl error");
	}
	return isset;
}

//
bool clientSocketCreate(TCP_CLIENT_S* client_obj) {
	int ret = socket(client_obj->resolved_server->ai_family, client_obj->resolved_server->ai_socktype, 0);
	if(ret < 0) {
		systemlog_error("Failed to allocate socket!");
		perror("Error is: ");
	} else client_obj->fd = ret;

	// Set SO_LINGER opt for the new client socket
	struct linger l_opt;
	l_opt.l_onoff = 1;	// on
	l_opt.l_linger = TIMEOUT_SECONDS;
	setsockopt(client_obj->fd, SOL_SOCKET, SO_LINGER, &l_opt, sizeof l_opt);

	return (ret >= 0);
}

//
int clientSocketConnect(TCP_CLIENT_S* client_obj) {
	return 0;
}

//
bool clientSocketClose(TCP_CLIENT_S* client_obj) {
	bool closed = false;
	if(client_obj->fd) {
		if( close(client_obj->fd) != 0 ) {
			systemlog_error("Socket closing fail!");
			perror("Error is: ");
		} else closed = true;
	}
	return closed;
}

//
int clientSend(TCP_CLIENT_S* client_obj, char* src_buffer, const size_t src_length, const int timeout_secs) {
	int ret;
	int sent_total = 0;
	int loopsafe = timeout_secs * (1000 / etalon_write_delay_ms);	// each attempt is 10ms, total in secs

	// Write if available
	while( (sent_total < src_length) && (loopsafe > 0) ) {
		FD_ZERO(&client_obj->readset);	// build writeset
		FD_SET(client_obj->fd, &client_obj->writeset);
		// Last select invoke may break timeout substruct (it places values that left upon timeout if ready) - refill them before
		client_obj->timeout.tv_sec = timeout_secs;
		client_obj->timeout.tv_usec = 0;
		// Select uses maximum descriptor plus one - check socket's I/O descriptors for ready/write operations
		ret = select(client_obj->fd + 1, NULL, &client_obj->writeset, NULL, &client_obj->timeout);
		if(ret < 0) {
			systemlog_error("Socket selecting fail!");
			perror("Error is: ");
			return ret; // -1 while select errors
		} else if(ret == 0) {
			systemlog_error("Socket writing timeout!");
			return ret;	// 0 while timeout
		}
		if( !FD_ISSET(client_obj->fd, &client_obj->writeset) ) {
			systemlog_error("Socket write isn't available!");	// timeout actually
			return 0;
		}

		// Send
		ret = send(client_obj->fd, src_buffer + sent_total, src_length - sent_total, 0);	// 0 for flags
		if(ret < 0) {	// -1 is failure
			loopsafe--;
			if( (errno == EAGAIN) || (errno == EWOULDBLOCK) ) {	// non-blocking failure - try again
				// systemlog_warn("Socket not ready...");
				vTaskDelay(etalon_write_delay_ms / portTICK_PERIOD_MS);
				continue;
			} else {	// other failure - stop sending
				systemlog_error("Write failed!");
				perror("Error is: ");
				break;
			}
		} else if(ret == 0) {
			systemlog_error("Socket writing closed!");
			break;
		} else {	// got some write
			loopsafe = timeout_secs * (1000 / etalon_write_delay_ms);
			sent_total += ret;
		}
	}
	if(loopsafe <= 0) systemlog_warn("Socket writing timeout!");
	return sent_total;
}

//
int clientReceive(TCP_CLIENT_S* client_obj, char* dest_buffer, const size_t dest_length, const int timeout_secs) {
	int ret;
	int recv_total = 0;
	int loopsafe = timeout_secs * (1000 / etalon_read_delay_ms);	// each attempt is 10ms, total in secs

	bzero(dest_buffer, dest_length);	// fill buffer string with zeroes

	// Read if available
	while( (recv_total < dest_length - 1) && (loopsafe > 0) ) {
		// Build readset
		FD_ZERO(&client_obj->readset);
		FD_SET(client_obj->fd, &client_obj->readset);
		// Last select invoke may break timeout substruct (it places values that left upon timeout if ready) - refill them before
		client_obj->timeout.tv_sec = timeout_secs;
		client_obj->timeout.tv_usec = 0;
		// Select uses maximum descriptor plus one
		ret = select(client_obj->fd + 1, &client_obj->readset, NULL, NULL, &client_obj->timeout);
		if(ret < 0) {
			systemlog_error("Socket selecting fail!");
			perror("Error is: ");
			return ret; // -1 while select errors
		} else if(ret == 0) {
			systemlog_error("Socket receiving timeout!");
			return ret;	// 0 while timeout
		}
		// Check if socket is ready to receive
		if( !FD_ISSET(client_obj->fd, &client_obj->readset) ) {
			systemlog_error("Socket receiving not available!");	// timeout actually
			return 0;
		}

		// Receive
		ret = recv(client_obj->fd, dest_buffer + recv_total, dest_length - 1 - recv_total, 0);
		if(ret < 0) {	// -1 is failure
			loopsafe--;
			if( (errno == EAGAIN) || (errno == EWOULDBLOCK) ) {	// non-blocking failure - try again
				// systemlog_warn("Socket not ready...");
				vTaskDelay(etalon_read_delay_ms / portTICK_PERIOD_MS);
				continue;
			} else {	// other failure - stop receiving
				systemlog_error("Socket receiving fail!");
				perror("Error is: ");
				break;
			}
		} else if(ret == 0) {
			systemlog_warn("Socket receiving closed");
			break;
		} else {	// got some read
			loopsafe = timeout_secs * (1000 / etalon_read_delay_ms);
			recv_total += ret;
		}
	}
	if(loopsafe <= 0) systemlog_warn("Socket receiving timeout!");
	// systemlog("Done reading from socket ... Last read return=[%d] errno=[%d], total=[%d]", ret, errno, recv_total);
	return recv_total;
}

// Resolve IP address for connection
bool clientDNSResolve(TCP_CLIENT_S* client_obj, HTTP_HOST_S* server_obj) {
	int err = getaddrinfo(server_obj->domain, server_obj->port, &hints, &client_obj->resolved_server);
	if(err != 0 || client_obj->resolved_server == NULL) {
		systemlog_error("DNS lookup failed, err=[%d] !", err);
		return false;
	}
	// struct in_addr* addr = &((struct sockaddr_in *)client_obj->resolved_server->ai_addr)->sin_addr;
	// systemlog("DNS lookup succeeded, IP is [%s] ...", inet_ntoa_r(*addr, HTTP_REQUEST, sizeof(HTTP_REQUEST)));
	// systemlog("DNS lookup succeeded, IP is [%s] ...", inet_ntoa(*addr));
	// Note: inet_ntoa is non-reentrant, look at ipaddr_ntoa_r for "real" code
	return true;
}

//
int clientDNSFree(TCP_CLIENT_S* client_obj) {
	if(client_obj->resolved_server) freeaddrinfo(client_obj->resolved_server);
	return 0;
}

// // Connect socket to endpoint
// int clientConnect(TCP_CLIENT_S* client_obj) {
// 	if( connect(client_obj->fd, client_obj->resolved_server->ai_addr, client_obj->resolved_server->ai_addrlen) != 0 ) {
// 		if(errno == EINPROGRESS) {
// 			systemlog_success("connect EINPROGRESS OK ");
// 		} else {
// 			systemlog_error("Socket connect failed errno=%d", errno);
// 			HTTP_StopSend(&client.fd, client.resolved_server);
// 			return false;
// 		}
// 	}
// }

//
void HTTP_StopSend(TCP_CLIENT_S* client_obj) {
	clientSocketClose(client_obj);
	clientDNSFree(client_obj);
	vTaskDelay(2500 / portTICK_PERIOD_MS);
}

//
bool HTTP_SendTextFile(HTTP_HOST_S* server, FILE_OBJ_S* sending_file, char* response_dest, size_t response_dest_size) {
	systemlog_warn("Connecting to [%s:%s] ...", server->domain, server->port);
	if( response_dest != NULL ) response_dest[0] = '\0';
	HTTP_REQUEST[0] = '\0';

	// Create socket struct and pre-clear it
	clientClear(&HTTP_CLIENT);

	// Variables -start-
	size_t freadlen = 0;// read length from file
	int wlen = 0;		// written length to socket
	int64_t clen = 0;	// total length of HTTP request content's part
	char* filename = NULL;
	// Variables -end-

	// Get DNS
	if( !clientDNSResolve(&HTTP_CLIENT, server) ) return false;

	// Allocate socket for TCP transmission
	if( !clientSocketCreate(&HTTP_CLIENT) ) {
		HTTP_StopSend(&HTTP_CLIENT);
		return false;
	}

	// Switch socket to non-blocking mode
	if( !clientSetUnblocking(&HTTP_CLIENT, true) ) {
		HTTP_StopSend(&HTTP_CLIENT);
		return false;
	}

	// Connect socket to endpoint
	if( connect(HTTP_CLIENT.fd, HTTP_CLIENT.resolved_server->ai_addr, HTTP_CLIENT.resolved_server->ai_addrlen) != 0 ) {
		if(errno == EINPROGRESS) {
			// systemlog("connect EINPROGRESS OK");// pending to connect
		} else if(errno == EALREADY) {
			// systemlog("connect EALREADY OK");	// already connecting
		} else {
			systemlog_error("Socket connect failed errno=%d", errno);
			HTTP_StopSend(&HTTP_CLIENT);
			return false;
		}
	}

	// Open passed file
	sending_file->stream = sd_file_open(sending_file->path, "r");	// read mode
	if( sending_file->stream == NULL ) {
		systemlog_error("Cannot open file to send!");
		HTTP_StopSend(&HTTP_CLIENT);
		return false;
	}
	filename = sd_extract_filename(sending_file->path);

	// Form a HTTP request headers - content-Length must be calculated before assembling the query into request string
	clen =
		2/*doubledash*/ + strlen(HTTP_CBOUND) + 2/*CLRF*/ +
		strlen(HTTP_CDISP_CNAME) + 1/*quote*/ + strlen(filename) + 1/*quote*/ + 2/*CLRF*/ +
		strlen(HTTP_CTYPET) + 2/*CLRF*/ +
		2/*CLRF*/ +
		sd_file_size_stream(sending_file->stream) + 2/*CLRF*/ +
		2/*doubledash*/ + strlen(HTTP_CBOUND) + 2/*doubledash*/ + 2/*CLRF*/;
	// Compose the headers for HTTP request (POST-request with a multipart-form upload)
	if( strstr(server->port, "80") != NULL ) {	// if passed port is default one
		wlen += snprintf(HTTP_REQUEST + wlen, sizeof(HTTP_REQUEST) - wlen, "%s http://%s%s %s\r\n", HTTP_TYPE, server->domain, server->route, HTTP_PROTO);
		wlen += snprintf(HTTP_REQUEST + wlen, sizeof(HTTP_REQUEST) - wlen, "%s %s\r\n", HTTP_HOST, server->domain);
	} else {	// if port is other than 80
		wlen += snprintf(HTTP_REQUEST + wlen, sizeof(HTTP_REQUEST) - wlen, "%s http://%s:%s%s %s\r\n", HTTP_TYPE, server->domain, server->port, server->route, HTTP_PROTO);
		wlen += snprintf(HTTP_REQUEST + wlen, sizeof(HTTP_REQUEST) - wlen, "%s %s:%s\r\n", HTTP_HOST, server->domain, server->port);
	}
	wlen += snprintf(HTTP_REQUEST + wlen, sizeof(HTTP_REQUEST) - wlen, "%s\r\n", HTTP_UA);
	wlen += snprintf(HTTP_REQUEST + wlen, sizeof(HTTP_REQUEST) - wlen, "%s\r\n", HTTP_CONN);
	wlen += snprintf(HTTP_REQUEST + wlen, sizeof(HTTP_REQUEST) - wlen, "%s\r\n", HTTP_ACCEPT);
	wlen += snprintf(HTTP_REQUEST + wlen, sizeof(HTTP_REQUEST) - wlen, "%s %lld\r\n", HTTP_CLEN, clen);
	wlen += snprintf(HTTP_REQUEST + wlen, sizeof(HTTP_REQUEST) - wlen, "%s%s\r\n", HTTP_CTYPEM, HTTP_CBOUND);
	wlen += snprintf(HTTP_REQUEST + wlen, sizeof(HTTP_REQUEST) - wlen, "\r\n");
	wlen += snprintf(HTTP_REQUEST + wlen, sizeof(HTTP_REQUEST) - wlen, "--%s\r\n", HTTP_CBOUND);
	wlen += snprintf(HTTP_REQUEST + wlen, sizeof(HTTP_REQUEST) - wlen, "%s\"%s\"\r\n", HTTP_CDISP_CNAME, filename);
	wlen += snprintf(HTTP_REQUEST + wlen, sizeof(HTTP_REQUEST) - wlen, "%s\r\n", HTTP_CTYPET);
	wlen += snprintf(HTTP_REQUEST + wlen, sizeof(HTTP_REQUEST) - wlen, "\r\n");

	// Send headers
	if( clientSend(&HTTP_CLIENT, HTTP_REQUEST, strlen(HTTP_REQUEST), TIMEOUT_SECONDS) <= 0 ) {
		systemlog_error("Headers send fail!");
		sd_file_close(sending_file->stream);
		HTTP_StopSend(&HTTP_CLIENT);
		return false;
	}

	// Push file contents into socket stream by chunks
	while(true) {
		freadlen = fread(HTTP_REQUEST, 1, sizeof(HTTP_REQUEST)/2 , sending_file->stream);	// bufsize is 1400/2 = 700 bytes
		if(freadlen < 1) {
			if(!feof(sending_file->stream)) systemlog_error("Unexpected end of file reading!");
			break;
		}
		if( clientSend(&HTTP_CLIENT, HTTP_REQUEST, freadlen, TIMEOUT_SECONDS) <= 0 ) {
			systemlog_error("File send fail!");
			sd_file_close(sending_file->stream);
			HTTP_StopSend(&HTTP_CLIENT);
			return false;
		}
	}
	sd_file_close(sending_file->stream);

	snprintf(HTTP_REQUEST, sizeof(HTTP_REQUEST), "\r\n--%s--\r\n", HTTP_CBOUND);	// '--' is mandatory for starting and ending
	if( clientSend(&HTTP_CLIENT, HTTP_REQUEST, strlen(HTTP_REQUEST), TIMEOUT_SECONDS) <= 0 ) {
		systemlog_error("Content send failed!");
		HTTP_StopSend(&HTTP_CLIENT);
		return false;
	}

	// Read HTTP response
	if(response_dest != NULL) {
		clientReceive(&HTTP_CLIENT, response_dest, response_dest_size, TIMEOUT_SECONDS);
		// systemlog("Response is:\n%s", response_dest);
	}
	HTTP_StopSend(&HTTP_CLIENT);

	return true;
}
