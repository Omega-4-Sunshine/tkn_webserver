#include <stdio.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netdb.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <ctype.h>
#include <signal.h>

#include <stdlib.h>

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0   // macOS kennt das Flag nicht, dort hilft signal(SIGPIPE, SIG_IGN)
#endif

#define BACKLOG 10
#define BUFFER_CAPACITY 8192*2
#define PATH_MAX_LENGTH 256
#define RESOUCE_MAX_LENGTH 8192
#define MAX_RESOURCE_AMOUNT 100

// https://en.wikipedia.org/wiki/C_data_types
// COMPILE + RUN: make -C build && ./build/webserver 

//printf 'GET /index.html HTTP/1.1\r\nHost: localhost:1234\r\nConnection: close\r\n\r\n GET /index.html HTTP/1.1\r\nHost: localhost:1234\r\nConnection: close\r\n\r\n' | nc 127.0.0.1 1234

//git push -u origin main

//./test/check_submission.sh praxis1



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

struct Resource {
    int in_use;
    char path[PATH_MAX_LENGTH];
    char body[RESOUCE_MAX_LENGTH];
    int body_length;
} typedef Resource;


static Resource resources[MAX_RESOURCE_AMOUNT]; //static array

static struct Resource *find_resource(const char *path);
static int put_resource(const char *path, const char *body, size_t len);
static int delete_resource(const char *path);

static int send_all(int fd, const char *data, size_t len);
static void send_response(int fd, const char *status_line, const char *body, size_t body_len);

void handle_conversation(int new_fd);
void handle_one_request(int new_fd, RequestInfo info, char body[]);
void clear_one_request(char buffer[], int request_new_start_index);
RequestInfo find_Request_Info(char buffer[]);



int main(int argc, char* arguments_in[]) { // port_in[0] -> program name, port_in[1] -> IP, port[2] -> port

    if(argc != 3) {
        perror("INCORRECT_INPUT_ARGUMENT_AMOUNT");
        exit(1);
    }

    signal(SIGPIPE, SIG_IGN); // Schreiben auf geschlossene Verbindung soll den Server nicht beenden

    struct sockaddr_storage storage;
    socklen_t addr_size;
    struct addrinfo hints;
    struct addrinfo *res;

    int sockfd, new_fd; //file descriptors

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE;

    if(getaddrinfo(arguments_in[1], arguments_in[2], &hints, &res) != 0) {
        perror("GETADDRINFO");
        exit(1);
    } 

    if((sockfd = socket(res->ai_family, res->ai_socktype, res->ai_protocol)) == -1) {
        perror("SOCKET");
        exit(1);
    }

    int yes = 1;
    if(setsockopt(sockfd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes)) == -1) {
        perror("SETSOCKOPT");
        exit(1);
    }
    
    if(bind(sockfd, res->ai_addr, res->ai_addrlen) == -1) {
        perror("BIND");
        exit(1);
    }

    freeaddrinfo(res);

    if(listen(sockfd, BACKLOG) == -1) {
        perror("LISTEN");
        exit(1);
    }

    while(1) {
        addr_size = sizeof(storage); // muss vor jedem accept neu gesetzt werden
        if((new_fd = accept(sockfd, (struct sockaddr *)&storage, &addr_size)) == -1) {
            perror("ACCEPT");
            continue;
        }  
        
        handle_conversation(new_fd);

        close(new_fd);
    }
}

void handle_conversation(int new_fd) {


    char buffer[BUFFER_CAPACITY];
    memset(buffer,0,BUFFER_CAPACITY);
    char* buffer_write_ptr = buffer;
    int buffer_valid_bytes = 0;

    while(1) {
        int message_bytes_send = recv(new_fd, buffer_write_ptr, BUFFER_CAPACITY - buffer_valid_bytes - 1, 0);
        if(message_bytes_send < 0) {
            perror("RECV");
            return; // nur diese Verbindung beenden, nicht den ganzen Server
        } else if(message_bytes_send == 0) { //transmission finished succesfully
            return;
        }

        buffer_valid_bytes = buffer_valid_bytes + message_bytes_send;
        buffer_write_ptr = buffer_write_ptr + message_bytes_send;

        while(1) {
            char* request_end_ptr = strstr(buffer, "\r\n\r\n");
            if(request_end_ptr == NULL) { 
                break;
            }

            int message_end_index = request_end_ptr - buffer + 4;

            //create sanitized char[]
            char buffer_one_request[BUFFER_CAPACITY];
            memset(buffer_one_request,0,BUFFER_CAPACITY);
            for(int i = 0; i < message_end_index; i++) {
                buffer_one_request[i] = buffer[i];
            }

            char body[RESOUCE_MAX_LENGTH];
            memset(body, 0, RESOUCE_MAX_LENGTH);

            RequestInfo info = find_Request_Info(buffer_one_request); // get content length;

            if(info.requestType == INCORRECT) {
                info.content_length = 0; // bei kaputtem Request nicht auf einen Body warten
            }

            if(info.content_length > RESOUCE_MAX_LENGTH) {
                send_response(new_fd, "HTTP/1.1 400 Bad Request", NULL, 0);
                return; // Body passt nicht in unseren Puffer, Verbindung schliessen
            }

            //warten, bis der komplette Body im Buffer liegt
            int total_length = message_end_index + info.content_length;
            while(buffer_valid_bytes < total_length) {
                message_bytes_send = recv(new_fd, buffer_write_ptr, BUFFER_CAPACITY - buffer_valid_bytes - 1, 0);
                if(message_bytes_send <= 0) {
                    return; // Verbindung geschlossen oder Fehler
                }
                buffer_valid_bytes = buffer_valid_bytes + message_bytes_send;
                buffer_write_ptr = buffer_write_ptr + message_bytes_send;
            }

            memcpy(body, buffer + message_end_index, info.content_length);
            message_end_index = total_length; // Header + Body gehoeren zu diesem Request

            //here: have correct info-struct + body[] of message

            handle_one_request(new_fd, info, body);

            clear_one_request(buffer, message_end_index);

            buffer_valid_bytes = buffer_valid_bytes - message_end_index;
            buffer_write_ptr = buffer_write_ptr - message_end_index;
        }
    }
}

// ---
static struct Resource *find_resource(const char *path) {
    for (int i = 0; i < MAX_RESOURCE_AMOUNT; i++) {
        if (resources[i].in_use && strcmp(resources[i].path, path) == 0)
            return &resources[i];
    }
    return NULL;
}

// Rückgabe: 201 (neu), 204 (überschrieben), -1 (Tabelle voll)
static int put_resource(const char *path, const char *body, size_t len) {
    struct Resource *r = find_resource(path);
    int status = 204;
    if (r == NULL) {
        for (int i = 0; i < MAX_RESOURCE_AMOUNT; i++) {
            if (!resources[i].in_use) { r = &resources[i]; break; }
        }
        if (r == NULL) return -1;
        r->in_use = 1;
        strncpy(r->path, path, PATH_MAX_LENGTH - 1);
        r->path[PATH_MAX_LENGTH - 1] = '\0';
        status = 201;
    }
    memcpy(r->body, body, len);
    r->body_length = len;
    return status;
}

// Rückgabe: 204 (gelöscht), 404 (gab es nicht)
static int delete_resource(const char *path) {
    struct Resource *r = find_resource(path);
    if (r == NULL) return 404;
    r->in_use = 0;
    return 204;
}
// ---

static int send_all(int fd, const char *data, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = send(fd, data + sent, len - sent, MSG_NOSIGNAL);
        if (n < 0) return -1;
        sent += (size_t)n;
    }
    return 0;
}

static void send_response(int fd, const char *status_line,
                          const char *body, size_t body_len) {
    char header[256];
    int hlen = snprintf(header, sizeof(header),
                        "%s\r\nContent-Length: %zu\r\n\r\n", status_line, body_len);
    if (send_all(fd, header, (size_t)hlen) < 0) return;
    if (body_len > 0) send_all(fd, body, body_len);
}

static const struct { const char *path; const char *body; } static_resources[] = {
    { "/static/foo", "Foo" },
    { "/static/bar", "Bar" },
    { "/static/baz", "Baz" },
};



//has all the info in nice chunks, needs to switch response based on this data
void handle_one_request(int new_fd, RequestInfo info, char body[]) {
    if (info.requestType == INCORRECT) {
        send_response(new_fd, "HTTP/1.1 400 Bad Request", NULL, 0);
        return;
    }

    int is_dynamic = strncmp(info.path, "/dynamic/", 9) == 0;

    switch (info.requestType) {
    case GET: {
        // 1. statische Ressourcen
        for (size_t i = 0; i < sizeof(static_resources) / sizeof(static_resources[0]); i++) {
            if (strcmp(info.path, static_resources[i].path) == 0) {
                send_response(new_fd, "HTTP/1.1 200 OK",
                              static_resources[i].body, strlen(static_resources[i].body));
                return;
            }
        }
        // 2. dynamische Ressourcen
        if (is_dynamic) {
            struct Resource *r = find_resource(info.path);
            if (r != NULL) {
                send_response(new_fd, "HTTP/1.1 200 OK", r->body, r->body_length);
                return;
            }
        }
        // 3. alles andere
        send_response(new_fd, "HTTP/1.1 404 Not Found", NULL, 0);
        break;
    }

    case PUT: {
        if (!is_dynamic) {
            send_response(new_fd, "HTTP/1.1 403 Forbidden", NULL, 0);
            break;
        }
        if (info.content_length < 0 || info.content_length > RESOUCE_MAX_LENGTH) {
            send_response(new_fd, "HTTP/1.1 413 Content Too Large", NULL, 0);
            break;
        }
        int status = put_resource(info.path, body, (size_t)info.content_length);
        if (status == 201)      send_response(new_fd, "HTTP/1.1 201 Created", NULL, 0);
        else if (status == 204) send_response(new_fd, "HTTP/1.1 204 No Content", NULL, 0);
        else                    send_response(new_fd, "HTTP/1.1 507 Insufficient Storage", NULL, 0);
        break;
    }

    case DELETE: {
        if (!is_dynamic) {
            send_response(new_fd, "HTTP/1.1 403 Forbidden", NULL, 0);
            break;
        }
        if (delete_resource(info.path) == 204)
            send_response(new_fd, "HTTP/1.1 204 No Content", NULL, 0);
        else
            send_response(new_fd, "HTTP/1.1 404 Not Found", NULL, 0);
        break;
    }

    default: // POST, HEAD, OTHER ...
        send_response(new_fd, "HTTP/1.1 501 Not Implemented", NULL, 0);
        break;
    }
}



void clear_one_request(char buffer[], int request_new_start_index) {
    int j = 0;
    for(int i = request_new_start_index; i < BUFFER_CAPACITY; i++) {
        buffer[j] = buffer[i];
        j++;
    }
    while(j < BUFFER_CAPACITY) {
        buffer[j] = '\0';
        j++;
    }
}

//make more readable
RequestInfo find_Request_Info(char buffer[]) {

    RequestInfo info;
    memset(&info, 0, sizeof(info));
    info.requestType = INCORRECT;
    info.content_length = 0;   // kein Content-Length-Header -> kein Body

    char method[16] = {0};
    char path[1024] = {0};
    char version[16] = {0};
    int consumed = 0;

    //Startzeile: <Method> <URI> <HTTPVersion>\r\n
    if(sscanf(buffer, "%15s %1023s %15s%n", method, path, version, &consumed) != 3) {
        return info;
    }
    if(buffer[consumed] != '\r' || buffer[consumed + 1] != '\n') {
        return info; // zusaetzliche Tokens oder zu lange Woerter in der Startzeile
    }
    if(strncmp(version, "HTTP/", 5) != 0) {
        return info;
    }
    if(strlen(path) >= PATH_MAX_LENGTH) {
        return info;
    }

    strcpy(info.path, path);

    if(strcmp(method, "GET") == 0) {
        info.requestType = GET;
    } else if(strcmp(method, "PUT") == 0) {
        info.requestType = PUT;
    } else if(strcmp(method, "DELETE") == 0) {
        info.requestType = DELETE;
    } else if(strcmp(method, "POST") == 0) {
        info.requestType = POST;
    } else if(strcmp(method, "HEAD") == 0) {
        info.requestType = HEAD;
    } else {
        info.requestType = OTHER;
    }

    //look at headers <key>: <value>, Zeile fuer Zeile

    char* line = buffer + consumed + 2;

    while(1) {
        char* eol = strstr(line, "\r\n");
        if(eol == NULL || eol == line) {
            break; // leere Zeile = Ende der Header
        }

        char* colon = memchr(line, ':', eol - line); // nur am ERSTEN Doppelpunkt trennen
        if(colon == NULL || colon == line) {
            goto incorrect;
        }

        for(char* c = line; c < colon; c++) {
            if(isspace((unsigned char)*c)) {
                goto incorrect; // Key darf keine Leerzeichen enthalten
            }
        }

        if(colon - line == 14 && strncasecmp(line, "Content-Length", 14) == 0) {
            long v = strtol(colon + 1, NULL, 10);
            if(v < 0) {
                goto incorrect;
            }
            if(v > RESOUCE_MAX_LENGTH) {
                v = RESOUCE_MAX_LENGTH + 1; // wird in handle_conversation abgelehnt
            }
            info.content_length = (int)v;
        }

        line = eol + 2;
    }

    return info;

incorrect:
    info.requestType = INCORRECT;
    info.content_length = 0;
    return info;
}