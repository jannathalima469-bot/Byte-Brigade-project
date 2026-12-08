#ifndef SERVER_H
#define SERVER_H

#include <string>

void handleClient(int clientSocket, std::string clientIP);
void writeLog(std::string message);
std::string readFile(std::string filename);

#endif