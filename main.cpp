#include <mod/amlmod.h>
#include <android/log.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include <cstring>
#include <cstdio>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "GodotPhysics", __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "GodotPhysics", __VA_ARGS__)

MYMOD(net.user.godotphysics, GodotPhysicsBridge, 1.0, User)

int sockfd = -1;
struct sockaddr_in godotAddr;
uintptr_t pGameLib = 0;

void* (*FindPlayerPed)(int playerId) = nullptr;

void InitUDP() {
    sockfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (sockfd < 0) {
        LOGE("Gagal membuat socket UDP");
        return;
    }

    int flags = fcntl(sockfd, F_GETFL, 0);
    fcntl(sockfd, F_SETFL, flags | O_NONBLOCK);

    memset(&godotAddr, 0, sizeof(godotAddr));
    godotAddr.sin_family = AF_INET;
    godotAddr.sin_port = htons(8888);
    inet_pton(AF_INET, "127.0.0.1", &godotAddr.sin_addr);
    LOGI("Socket UDP siap menuju 127.0.0.1:8888");
}

void (*ProcessGame)() = nullptr;
void HookOf_ProcessGame() {
    if (ProcessGame) ProcessGame();

    if (sockfd < 0 || !FindPlayerPed) return;
    void* player = FindPlayerPed(-1);
    if (!player) return;

    const char* msg = "HIT,0.0,0.0,0.2";
    sendto(sockfd, msg, strlen(msg), 0, (struct sockaddr*)&godotAddr, sizeof(godotAddr));

    char buffer[128];
    socklen_t len = sizeof(godotAddr);
    int n = recvfrom(sockfd, buffer, sizeof(buffer) - 1, 0, (struct sockaddr*)&godotAddr, &len);
    if (n > 0) {
        buffer[n] = '\0';
    }
}

extern "C" void OnModLoad() {
    pGameLib = aml->GetLib("libGTASA.so");
    if (!pGameLib) {
        LOGE("libGTASA.so tidak ditemukan!");
        return;
    }

    InitUDP();

    uintptr_t symFindPlayer = aml->GetSym(pGameLib, "_Z13FindPlayerPedi");
    if (symFindPlayer != 0) {
        SET_TO(FindPlayerPed, symFindPlayer);
    }

    uintptr_t symProcess = aml->GetSym(pGameLib, "_ZN5CGame7ProcessEv");
    if (symProcess != 0) {
        HOOK(ProcessGame, symProcess);
        LOGI("Hook CGame::Process berhasil dipasang!");
    } else {
        LOGE("Simbol CGame::Process tidak ditemukan, melewati hook agar tidak FC.");
    }
}
