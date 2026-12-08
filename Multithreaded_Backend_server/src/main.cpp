#include <arpa/inet.h>
#include <atomic>
#include <csignal>
#include <cstring>
#include <fstream>
#include <iostream>
#include <mutex>
#include <netinet/in.h>
#include <sstream>
#include <string>
#include <sys/socket.h>
#include <unistd.h>

#include "thread_pool.h"
#include "server.h"

namespace {
constexpr int PORT = 8080;
constexpr int WORKER_THREADS = 4;

std::atomic<bool> running(true);
std::atomic<int> totalRequests(0);
std::atomic<int> activeConnections(0);

std::string loadPage(const std::string& path) {
    std::ifstream file(path);

    if (!file) {
        return "<h1>Page not found</h1>";
    }

    std::stringstream buffer;
    buffer << file.rdbuf();

    return buffer.str();
}

void sendResponse(int clientSocket, const std::string& status,
                  const std::string& body,
                  const std::string& contentType = "text/html") {

    std::string response =
        "HTTP/1.1 " + status + "\r\n"
        "Content-Type: " + contentType + "; charset=UTF-8\r\n"
        "Content-Length: " + std::to_string(body.size()) + "\r\n"
        "Connection: close\r\n\r\n" + body;

    size_t sent = 0;

    while (sent < response.size()) {
        ssize_t result = send(
            clientSocket,
            response.c_str() + sent,
            response.size() - sent,
            0
        );

        if (result <= 0) {
            break;
        }

        sent += static_cast<size_t>(result);
    }
}
}

void logMessage(const std::string& message) {
    static std::mutex logMutex;
    std::lock_guard<std::mutex> lock(logMutex);

    std::ofstream log("logs/server.log", std::ios::app);

    if (log) {
        log << message << '\n';
    }
}

void handleClient(int clientSocket) {
    activeConnections++;

    char buffer[4096] = {0};

    ssize_t bytesRead = recv(
        clientSocket,
        buffer,
        sizeof(buffer) - 1,
        0
    );

    if (bytesRead > 0) {
        std::string request(buffer, static_cast<size_t>(bytesRead));

        totalRequests++;

        std::string status = "200 OK";
        std::string body;

        if (request.find("GET /dashboard.html ") == 0) {
            body = loadPage("www/dashboard.html");
        }
        else if (request.find("GET /status ") == 0) {
            body =
                "<html><body><h1>Server Status</h1>"
                "<p>Status: Running</p>"
                "<p>Port: 8080</p>"
                "<p>Worker Threads: 4</p>"
                "<p>Total Requests: " +
                std::to_string(totalRequests.load()) +
                "</p><p>Active Connections: " +
                std::to_string(activeConnections.load()) +
                "</p></body></html>";
        }
        else if (request.find("GET / ") == 0 ||
                 request.find("GET /index.html ") == 0) {
            body = loadPage("www/index.html");
        }
        else {
            status = "404 Not Found";
            body = loadPage("www/404.html");
        }

        sendResponse(clientSocket, status, body);

        size_t lineEnd = request.find("\r\n");

        logMessage(
            "Request received: " +
            request.substr(0, lineEnd)
        );
    }

    close(clientSocket);
    activeConnections--;
}

void stopServer(int) {
    running = false;
}

int main() {
    signal(SIGINT, stopServer);

    int serverSocket = socket(AF_INET, SOCK_STREAM, 0);

    if (serverSocket < 0) {
        std::cerr << "Socket creation failed\n";
        return 1;
    }

    int option = 1;

    setsockopt(
        serverSocket,
        SOL_SOCKET,
        SO_REUSEADDR,
        &option,
        sizeof(option)
    );

    sockaddr_in serverAddress{};

    serverAddress.sin_family = AF_INET;
    serverAddress.sin_addr.s_addr = INADDR_ANY;
    serverAddress.sin_port = htons(PORT);

    if (bind(
        serverSocket,
        reinterpret_cast<sockaddr*>(&serverAddress),
        sizeof(serverAddress)
    ) < 0) {
        std::cerr << "Bind failed! Port 8080 may already be in use.\n";
        close(serverSocket);
        return 1;
    }

    if (listen(serverSocket, 10) < 0) {
        std::cerr << "Listen failed\n";
        close(serverSocket);
        return 1;
    }

    ThreadPool pool(WORKER_THREADS);

    std::cout
        << "Byte Brigade server running at http://127.0.0.1:"
        << PORT
        << "\nPress Ctrl+C to stop.\n";

    while (running) {
        sockaddr_in clientAddress{};
        socklen_t clientLength = sizeof(clientAddress);

        int clientSocket = accept(
            serverSocket,
            reinterpret_cast<sockaddr*>(&clientAddress),
            &clientLength
        );

        if (clientSocket >= 0) {
            pool.enqueue([clientSocket]() {
                handleClient(clientSocket);
            });
        }
        else if (running) {
            std::cerr << "Client connection failed\n";
        }
    }

    close(serverSocket);

    std::cout << "\nServer stopped.\n";

    return 0;
}