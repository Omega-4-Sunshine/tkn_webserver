#include <stdio.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netdb.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <ctype.h>
#include <signal.h>
#include <arpa/inet.h>
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>


#include <stdlib.h>

// other file includes
#include "includes/http.h"
#include "includes/util.h"

#define BACKLOG 10
#define BUFFER_CAPACITY 8192*2
#define PATH_MAX_LENGTH 256
#define RESOUCE_MAX_LENGTH 8192
#define MAX_RESOURCE_AMOUNT 100

#define SERVER_SOCKET_AMOUNT 2

// https://en.wikipedia.org/wiki/C_data_types

// Cmake -C build && ./build/webserver 
// ./test/check_submission.sh praxis1

//printf 'GET /index.html HTTP/1.1\r\nHost: localhost:1234\r\nConnection: close\r\n\r\n GET /index.html HTTP/1.1\r\nHost: localhost:1234\r\nConnection: close\r\n\r\n' | nc 127.0.0.1 1234


// * Request Info + Type data structures -------------
enum RequestType {
    GET,
    POST,
    PUT,
    DELETE,
    HEAD,
    OTHER,      // syntaktisch korrekte, aber unbekannte Methode -> 501
    INCORRECT   // syntaktisch inkorrekt -> 400
} typedef RequestType;

struct RequestInfo {
    RequestType requestType;
    char path[PATH_MAX_LENGTH];
    int content_length;
} typedef RequestInfo;
// * -------------------------------------------------

// * Resource data structure -------------------------
struct Resource {
    int in_use;
    char path[PATH_MAX_LENGTH];
    char body[RESOUCE_MAX_LENGTH];
    int body_length;
} typedef Resource;

static Resource resources[MAX_RESOURCE_AMOUNT]; 
// * -------------------------------------------------



// TODO ---- copied from reference -------------------
void send_reply(int conn, struct request *request) {

    // Create a buffer to hold the HTTP reply
    char buffer[HTTP_MAX_SIZE];
    char *reply = buffer;
    size_t offset = 0;

    fprintf(stderr, "Handling %s request for %s (%lu byte payload)\n",
            request->method, request->uri, request->payload_length);

    if (strcmp(request->method, "GET") == 0) {
        // Find the resource with the given URI in the 'resources' array.
        size_t resource_length;
        const char *resource =
            get(request->uri, resources, MAX_RESOURCE_AMOUNT, &resource_length);

        if (resource) {
            size_t payload_offset =
                sprintf(reply, "HTTP/1.1 200 OK\r\nContent-Length: %lu\r\n\r\n",
                        resource_length);
            memcpy(reply + payload_offset, resource, resource_length);
            offset = payload_offset + resource_length;
        } else {
            reply = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n\r\n";
            offset = strlen(reply);
        }
    } else if (strcmp(request->method, "PUT") == 0) {
        // Try to set the requested resource with the given payload in the
        // 'resources' array.
        if (set(request->uri, request->payload, request->payload_length,
                resources, MAX_RESOURCE_AMOUNT)) {
            reply = "HTTP/1.1 204 No Content\r\n\r\n";
        } else {
            reply = "HTTP/1.1 201 Created\r\nContent-Length: 0\r\n\r\n";
        }
        offset = strlen(reply);
    } else if (strcmp(request->method, "DELETE") == 0) {
        // Try to delete the requested resource from the 'resources' array
        if (delete (request->uri, resources, MAX_RESOURCE_AMOUNT)) {
            reply = "HTTP/1.1 204 No Content\r\n\r\n";
        } else {
            reply = "HTTP/1.1 404 Not Found\r\n\r\n";
        }
        offset = strlen(reply);
    } else {
        reply = "HTTP/1.1 501 Method Not Supported\r\n\r\n";
        offset = strlen(reply);
    }

    // Send the reply back to the client
    if (send(conn, reply, offset, 0) == -1) {
        perror("send");
        close(conn);
    }
}

/**
 * Processes an incoming packet from the client.
 *
 * @param conn The socket descriptor representing the connection to the client.
 * @param buffer A pointer to the incoming packet's buffer.
 * @param n The size of the incoming packet.
 *
 * @return Returns the number of bytes processed from the packet.
 *         If the packet is successfully processed and a reply is sent, the
 * return value indicates the number of bytes processed. If the packet is
 * malformed or an error occurs during processing, the return value is -1.
 *
 */
ssize_t process_packet(int conn, char *buffer, size_t n) {
    struct request request = {
        .method = NULL, .uri = NULL, .payload = NULL, .payload_length = -1};
    ssize_t bytes_processed = parse_request(buffer, n, &request);

    if (bytes_processed > 0) {
        send_reply(conn, &request);

        // Check the "Connection" header in the request to determine if the
        // connection should be kept alive or closed.
        const string connection_header = get_header(&request, "Connection");
        if (connection_header && strcmp(connection_header, "close")) {
            return -1;
        }
    } else if (bytes_processed == -1) {
        // If the request is malformed or an error occurs during processing,
        // send a 400 Bad Request response to the client.
        const string bad_request = "HTTP/1.1 400 Bad Request\r\n\r\n";
        send(conn, bad_request, strlen(bad_request), 0);
        printf("Received malformed request, terminating connection.\n");
        close(conn);
        return -1;
    }

    return bytes_processed;
}

/**
 * Sets up the connection state for a new socket connection.
 *
 * @param state A pointer to the connection_state structure to be initialized.
 * @param sock The socket descriptor representing the new connection.
 *
 */
static void connection_setup(struct connection_state *state, int sock) {
    // Set the socket descriptor for the new connection in the connection_state
    // structure.
    state->sock = sock;

    // Set the 'end' pointer of the state to the beginning of the buffer.
    state->end = state->buffer;

    // Clear the buffer by filling it with zeros to avoid any stale data.
    memset(state->buffer, 0, HTTP_MAX_SIZE);
}

/**
 * Discards the front of a buffer
 *
 * @param buffer A pointer to the buffer to be modified.
 * @param discard The number of bytes to drop from the front of the buffer.
 * @param keep The number of bytes that should be kept after the discarded
 * bytes.
 *
 * @return Returns a pointer to the first unused byte in the buffer after the
 * discard.
 * @example buffer_discard(ABCDEF0000, 4, 2):
 *          ABCDEF0000 ->  EFCDEF0000 -> EF00000000, returns pointer to first 0.
 */
char *buffer_discard(char *buffer, size_t discard, size_t keep) {
    memmove(buffer, buffer + discard, keep);
    memset(buffer + keep, 0, discard); // invalidate buffer
    return buffer + keep;
}

/**
 * Handles incoming connections and processes data received over the socket.
 *
 * @param state A pointer to the connection_state structure containing the
 * connection state.
 * @return Returns true if the connection and data processing were successful,
 * false otherwise. If an error occurs while receiving data from the socket, the
 * function exits the program.
 */
int handle_connection(struct connection_state *state) {
    // Calculate the pointer to the end of the buffer to avoid buffer overflow
    const char *buffer_end = state->buffer + HTTP_MAX_SIZE;

    // Check if an error occurred while receiving data from the socket
    ssize_t bytes_read =
        recv(state->sock, state->end, buffer_end - state->end, 0);
    if (bytes_read == -1) {
        perror("recv");
        close(state->sock);
        exit(EXIT_FAILURE);
    } else if (bytes_read == 0) {
        close(state->sock); // ! this was added
        return 0;
    }

    char *window_start = state->buffer;
    char *window_end = state->end + bytes_read;

    ssize_t bytes_processed = 0;
    while ((bytes_processed = process_packet(state->sock, window_start,
                                             window_end - window_start)) > 0) {
        window_start += bytes_processed;
    }
    if (bytes_processed == -1) {
        return 0;
    }

    state->end = buffer_discard(state->buffer, window_start - state->buffer,
                                window_end - window_start);
    return 1;
}

/**
 * Derives a sockaddr_in structure from the provided host and port information.
 *
 * @param host The host (IP address or hostname) to be resolved into a network
 * address.
 * @param port The port number to be converted into network byte order.
 *
 * @return A sockaddr_in structure representing the network address derived from
 * the host and port.
 */
static struct sockaddr_in derive_sockaddr(const char *host, const char *port) {
    struct addrinfo hints = {
        .ai_family = AF_INET,
    };
    struct addrinfo *result_info;

    // Resolve the host (IP address or hostname) into a list of possible
    // addresses.
    int returncode = getaddrinfo(host, port, &hints, &result_info);
    if (returncode) {
        fprintf(stderr, "Error parsing host/port");
        exit(EXIT_FAILURE);
    }

    // Copy the sockaddr_in structure from the first address in the list
    struct sockaddr_in result = *((struct sockaddr_in *)result_info->ai_addr);

    // Free the allocated memory for the result_info
    freeaddrinfo(result_info);
    return result;
}

/**
 * Sets up a TCP server socket and binds it to the provided sockaddr_in address.
 *
 * @param addr The sockaddr_in structure representing the IP address and port of
 * the server.
 *
 * @return The file descriptor of the created TCP server socket.
 */
static int setup_server_socket(struct sockaddr_in addr) {
    const int enable = 1;
    const int backlog = 1;

    // Create a socket
    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock == -1) {
        perror("socket");
        exit(EXIT_FAILURE);
    }

    // Avoid dead lock on connections that are dropped after poll returns but
    // before accept is called
    if (fcntl(sock, F_SETFL, O_NONBLOCK) == -1) {
        perror("fcntl");
        exit(EXIT_FAILURE);
    }

    // Set the SO_REUSEADDR socket option to allow reuse of local addresses
    if (setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &enable, sizeof(enable)) ==
        -1) {
        perror("setsockopt");
        exit(EXIT_FAILURE);
    }

    // Bind socket to the provided address
    if (bind(sock, (struct sockaddr *)&addr, sizeof(addr)) == -1) {
        perror("bind");
        close(sock);
        exit(EXIT_FAILURE);
    }

    // Start listening on the socket with maximum backlog of 1 pending
    // connection
    if (listen(sock, backlog)) {
        perror("listen");
        exit(EXIT_FAILURE);
    }

    return sock;
}
// TODO ------------------------------------------








int main(int argc, char* arguments_in[]) { // port_in[0] -> program name, port_in[1] -> IP, port[2] -> port // ! MAIN

    // basic TCP flow: getaddrinf() -> socket() -> set_socket_options -> bind() -> listen() -> poll()-Schleife für: accept() -> recv()/send() -> close()

    if(argc != 3) {return EXIT_FAILURE;} // fail if wrong input argument count


    struct addrinfo *address_info;

    // * set up hints for getaddrinfo() ------------
    struct addrinfo hints; 

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET; // IP_4 vs UP_6
    hints.ai_socktype = SOCK_STREAM; // connection orientated or free
    hints.ai_flags = AI_PASSIVE; 
    // * -------------------------------------------

    if(getaddrinfo(arguments_in[1],arguments_in[2], &hints, &address_info) != 0) { perror("GETADDRINFO"); exit(1);} // set adress_info
    

    // * set up server listening socket ------------
    int server_socket_file_descriptor = -1;
    if((server_socket_file_descriptor = socket(address_info->ai_family,address_info->ai_socktype,address_info->ai_protocol)) == -1) {perror("SOCKET"); exit(1);} // create socket and return file descriptor

    int yes = 1;
    if((setsockopt(server_socket_file_descriptor, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes))) == -1) {perror("SETSOCKOPT"); exit(1);} // set settings of socket (so local adresses can be reused)

    if((bind(server_socket_file_descriptor, address_info->ai_addr, address_info->ai_addrlen)) == -1) {perror("BIND"); exit(1);} // bind socket to specific ip + port

    if((listen(server_socket_file_descriptor, BACKLOG)) == -1) {perror("LISTEN"); exit(1);} // make socket passive listener, which gets connection-requests -> then waits for accept()

    freeaddrinfo(address_info); // no longer needed as socket is set up

    // * ------------------------------------------

    struct pollfd sockets[SERVER_SOCKET_AMOUNT] = { // array of pollfd structs : (int fd, short events, short revents) revents = what happend
        {.fd = server_socket_file_descriptor, .events = POLLIN},
        {.fd = -1, .events = 0}
    };

    struct connection_state connection_state = {0};

    while(1) {

        int sockets_ready = poll(sockets,SERVER_SOCKET_AMOUNT, -1); // returns how many sockets have revents != 0 (something happend) -> so wait until something happens
        if(sockets_ready == -1) {perror("POLL"); exit(1);}

        for(int curent_socket_id = 0; curent_socket_id < SERVER_SOCKET_AMOUNT; curent_socket_id++) { // go through all server sockets

            if(sockets[curent_socket_id].revents != POLLIN) { continue; } // go to next socket if nothing changed at curent socket

            int curent_socket_file_descriptor = sockets[curent_socket_id].fd;

            if(curent_socket_file_descriptor = server_socket_file_descriptor) { // if curent socket is server socket (which takes new requests)

                int conversation_socket_file_descriptor = accept(server_socket_file_descriptor, NULL, NULL);
                if(conversation_socket_file_descriptor == -1) {
                    close(server_socket_file_descriptor);
                    perror("ACCEPT");
                    exit(1);
                }
                
                // set up the connection -> change values in sockets[]
                connection_setup(&connection_state, conversation_socket_file_descriptor);

                sockets[0].events = 0;
                sockets[1].fd = conversation_socket_file_descriptor;
                sockets[1].events = POLLIN; // am Anfang war bei 0, also nimmt nichts an, jetzt schon


            } else { // if other socket (so conversation socket)
                
                // handle the curent request
                // look if conversaion has ended -> if so unblock the socket[0] and reset socket [1]

                //state.sock == curent_socket_file_descritor should be true, as one currently ongoing conversation

                int connection_terminated = handle_connection(&connection_state);

                if(connection_terminated != 0) {
                    sockets[0].events = POLLIN;
                    sockets[1].fd = -1;
                    sockets[1].events = 0;
                }
            }
        }
    }
}