#include <iostream>
#include <sys/socket.h>
#include <netinet/in.h>
#include <unistd.h>

using namespace std;

int main() {
    int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd == -1) {
        cerr << "Socket creation failed" << endl;
        return 1;
    }
    cout << "Socket created successfully" << endl;

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(8080);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    if (bind(server_fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == -1) {
        cerr << "Bind failed" << endl;
        close(server_fd);
        return 1;
    }
    cout << "Bind successful" << endl;

    if (listen(server_fd, 5) == -1) {
        cerr << "Listen failed" << endl;
        close(server_fd);
        return 1;
    }
    cout << "Server is listening on port 8080" << endl;

    int client_fd = accept(server_fd, nullptr, nullptr);
    if (client_fd == -1) {
        cerr << "Client not connected" << endl;
        close(server_fd);
        return 1;
    }

    cout << "Client connected";

    close(server_fd);
    return 0;
}