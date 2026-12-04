#include <iostream>
#include <sys/socket.h>
#include <netinet/in.h>
#include <unistd.h>

using namespace std;

int main() {
    int server_sc = socket(AF_INET, SOCK_STREAM, 0);
    if (server_sc == -1) {
        cerr << "Socket creation failed" << endl;
        return 1;
    }
    cout << "Socket created successfully" << endl;

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(8080);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    if (bind(server_sc, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == -1) {
        cerr << "Bind failed" << endl;
        close(server_sc);
        return 1;
    }
    cout << "Bind successful" << endl;

    if (listen(server_sc, 5) == -1) {
        cerr << "Listen failed" << endl;
        close(server_sc);
        return 1;
    }
    cout << "Server is listening on port 8080" << endl;

    int client_sc = accept(server_sc, nullptr, nullptr);
    if (client_sc == -1) {
        cerr << "Accept failed" << endl;
        close(server_sc);
        return 1;
    }
    cout << "Client connected";

    char buffer[1024];
    ssize_t received = recv(client_sc, buffer, sizeof(buffer), 0);

    if (received == -1) {
        cerr << "Receive failed";
        close(client_sc);
        close(server_sc);
        return 1;
    }
    if () {
        
    }

    cout << "Received " << received << " bytes" << endl;

    close(client_sc);
    close(server_sc);
    return 0;
}