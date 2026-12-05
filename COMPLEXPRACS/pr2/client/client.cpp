#include <iostream>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <unistd.h>

using namespace std;

int main() {    
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(8080);

    if (inet_pton(AF_INET, "192.168.0.20", &address.sin_addr) != 1) {
        cerr << "Invalid server address" << endl;
        close(client_sc);
        return 1;
    }

    if (connect(client_sc, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == -1) {
        cerr << "Could not connect to server" << endl;
        close(client_sc);
        return 1;
    }

    cout << "Connected to server" << endl;

    close(client_sc);
    return 0;
}