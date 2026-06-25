#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <sys/wait.h>
#include <signal.h>
#include "keyValStore.h"

#define PORT 5678
#define BUFFER_SIZE 1024

// Prüft, ob ein String nur aus Buchstaben und Ziffern besteht (alphanumerisch)
int is_alphanumeric(char* str) {
    if (str[0] == '\0') return 0;
    for (int i = 0; str[i] != '\0'; i++) {
        if (!isalnum((unsigned char)str[i])) {
            return 0;
        }
    }
    return 1;
}

// Bearbeitet einen verbundenen Client in einer Schleife
void handle_client(int client_fd) {
    char recvbuf[BUFFER_SIZE];
    char line[BUFFER_SIZE];
    char response[BUFFER_SIZE];
    char result[MAX_VAL_LEN];
    int line_len = 0;

    // Merkt sich, ob DIESER Client gerade in einer Transaktion ist
    int in_transaction = 0;

    while (1) {
        memset(recvbuf, 0, BUFFER_SIZE);
        int bytes = read(client_fd, recvbuf, BUFFER_SIZE - 1);
        if (bytes <= 0) break;

        for (int i = 0; i < bytes; i++) {
            char c = recvbuf[i];

            if (c == '\n') {
                line[line_len] = '\0';
                if (line_len > 0 && line[line_len - 1] == '\r') {
                    line[line_len - 1] = '\0';
                }

                if (strlen(line) == 0) {
                    line_len = 0;
                    continue;
                }

                char cmd[16] = "", key[256] = "", value[256] = "";
                int parts = sscanf(line, "%15s %255s %255s", cmd, key, value);

                memset(response, 0, BUFFER_SIZE);

                // ---- BEG: Transaktion starten (exklusiver Zugriff) ----
                if (strcmp(cmd, "BEG") == 0) {
                    store_lock();           // Schlüssel nehmen (wartet ggf.)
                    in_transaction = 1;
                    snprintf(response, BUFFER_SIZE, "BEG:success\n");

                // ---- END: Transaktion beenden ----
                } else if (strcmp(cmd, "END") == 0) {
                    if (in_transaction) {
                        store_unlock();     // Schlüssel zurückgeben
                        in_transaction = 0;
                        snprintf(response, BUFFER_SIZE, "END:success\n");
                    } else {
                        snprintf(response, BUFFER_SIZE, "END:no_transaction\n");
                    }

                // ---- GET ----
                } else if (strcmp(cmd, "GET") == 0 && parts >= 2) {
                    if (!is_alphanumeric(key)) {
                        snprintf(response, BUFFER_SIZE, "ERROR:invalid_key\n");
                    } else if (get(key, result) == 0) {
                        snprintf(response, BUFFER_SIZE, "GET:%s:%s\n", key, result);
                    } else {
                        snprintf(response, BUFFER_SIZE, "GET:%s:key_nonexistent\n", key);
                    }

                // ---- PUT ----
                } else if (strcmp(cmd, "PUT") == 0 && parts == 3) {
                    if (!is_alphanumeric(key) || !is_alphanumeric(value)) {
                        snprintf(response, BUFFER_SIZE, "ERROR:invalid_input\n");
                    } else {
                        put(key, value);
                        snprintf(response, BUFFER_SIZE, "PUT:%s:%s\n", key, value);
                    }

                // ---- DEL ----
                } else if (strcmp(cmd, "DEL") == 0 && parts >= 2) {
                    if (!is_alphanumeric(key)) {
                        snprintf(response, BUFFER_SIZE, "ERROR:invalid_key\n");
                    } else if (del(key) == 0) {
                        snprintf(response, BUFFER_SIZE, "DEL:%s:key_deleted\n", key);
                    } else {
                        snprintf(response, BUFFER_SIZE, "DEL:%s:key_nonexistent\n", key);
                    }

                // ---- QUIT ----
                } else if (strcmp(cmd, "QUIT") == 0) {
                    // Falls Client mitten in Transaktion quittet: Schlüssel freigeben!
                    if (in_transaction) {
                        store_unlock();
                        in_transaction = 0;
                    }
                    close(client_fd);
                    return;

                // ---- Unbekannter Befehl ----
                } else {
                    snprintf(response, BUFFER_SIZE, "ERROR:unknown_command\n");
                }

                write(client_fd, response, strlen(response));
                line_len = 0;

            } else {
                if (line_len < BUFFER_SIZE - 1) {
                    line[line_len++] = c;
                }
            }
        }
    }

    // Sicherheit: falls Verbindung abbricht während Transaktion -> freigeben
    if (in_transaction) {
        store_unlock();
    }
    close(client_fd);
}

int main() {
    int server_fd, client_fd;
    struct sockaddr_in server_addr, client_addr;
    socklen_t client_len = sizeof(client_addr);

    // Shared Memory + Semaphore einrichten (VOR fork!)
    store_init();

    // Verhindert "Zombie-Prozesse"
    signal(SIGCHLD, SIG_IGN);

    server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd < 0) {
        perror("socket failed");
        exit(1);
    }

    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    server_addr.sin_family = AF_INET;
    server_addr.sin_addr.s_addr = INADDR_ANY;
    server_addr.sin_port = htons(PORT);

    if (bind(server_fd, (struct sockaddr*)&server_addr, sizeof(server_addr)) < 0) {
        perror("bind failed");
        exit(1);
    }

    if (listen(server_fd, 5) < 0) {
        perror("listen failed");
        exit(1);
    }

    printf("Server laeuft auf Port %d...\n", PORT);

    while (1) {
        client_fd = accept(server_fd, (struct sockaddr*)&client_addr, &client_len);
        if (client_fd < 0) {
            perror("accept failed");
            continue;
        }

        pid_t pid = fork();

        if (pid == 0) {
            // Kindprozess: bearbeitet diesen Client
            close(server_fd);
            handle_client(client_fd);
            exit(0);

        } else if (pid > 0) {
            // Elternprozess: nimmt nächsten Client an
            close(client_fd);

        } else {
            perror("fork failed");
            close(client_fd);
        }
    }

    close(server_fd);
    return 0;
}