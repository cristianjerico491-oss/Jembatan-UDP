#include <mod/amlmod.h>
#include <android/log.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include <cstring>
#include <cstdio>
#include <cmath>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "GodotPhysics", __VA_ARGS__)

MYMOD(net.user.godotphysics, GodotPhysicsBridge, 1.0, User)

int sockfd = -1;
struct sockaddr_in godotAddr;
uintptr_t pGameLib = 0;

struct CVector { float x, y, z; };
struct CMatrix {
    CVector right; uint32_t pad1;
    CVector up;    uint32_t pad2;
    CVector at;    uint32_t pad3;
    CVector pos;   uint32_t pad4;
};

void* (*FindPlayerPed)(int playerId) = nullptr;

CMatrix* GetEntityMatrix(void* entity) {
    if (!entity) return nullptr;
    uintptr_t matPtr = *(uintptr_t*)((uintptr_t)entity + 0x14);
    if (matPtr < 0x10000) return nullptr;
    return (CMatrix*)matPtr;
}

void InitUDP() {
    sockfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (sockfd < 0) return;

    int flags = fcntl(sockfd, F_GETFL, 0);
    fcntl(sockfd, F_SETFL, flags | O_NONBLOCK);

    memset(&godotAddr, 0, sizeof(godotAddr));
    godotAddr.sin_family = AF_INET;
    godotAddr.sin_port = htons(8888);
    inet_pton(AF_INET, "127.0.0.1", &godotAddr.sin_addr);
}

void* activeTargetPed = nullptr;
CVector basePos = {0, 0, 0};

void (*ProcessGame)() = nullptr;
void HookOf_ProcessGame() {
    if (ProcessGame) ProcessGame();

    if (sockfd < 0 || !FindPlayerPed) return;
    void* player = FindPlayerPed(-1);
    if (!player) return;

    // Pastikan CJ sudah masuk ke dunia game (bukan di layar loading hitam)
    CMatrix* pMat = GetEntityMatrix(player);
    if (!pMat || (pMat->pos.x == 0.0f && pMat->pos.y == 0.0f)) return;

    // Ambil NPC yang sedang ditarget/dipukul CJ (offset 0x79C di CPlayerPed 32-bit)
    uintptr_t targetAddr = *(uintptr_t*)((uintptr_t)player + 0x79C);
    void* targetPed = (targetAddr > 0x10000) ? (void*)targetAddr : nullptr;

    if (targetPed && targetPed != player) {
        CMatrix* nMat = GetEntityMatrix(targetPed);
        if (nMat) {
            if (activeTargetPed != targetPed) {
                activeTargetPed = targetPed;
                basePos = nMat->pos;

                float fx = pMat->up.x * 15.0f;
                float fy = pMat->up.y * 15.0f;
                char hitMsg[64];
                snprintf(hitMsg, sizeof(hitMsg), "HIT,%.2f,%.2f,10.0", fx, fy);
                sendto(sockfd, hitMsg, strlen(hitMsg), 0, (struct sockaddr*)&godotAddr, sizeof(godotAddr));
            } else {
                const char* ping = "PING";
                sendto(sockfd, ping, strlen(ping), 0, (struct sockaddr*)&godotAddr, sizeof(godotAddr));
            }
        }
    } else {
        activeTargetPed = nullptr;
    }

    // Terima balasan posisi & kemiringan dari Godot
    char buffer[128];
    socklen_t len = sizeof(godotAddr);
    int n = recvfrom(sockfd, buffer, sizeof(buffer) - 1, 0, (struct sockaddr*)&godotAddr, &len);
    if (n > 0 && activeTargetPed) {
        buffer[n] = '\0';
        float gx, gy, gz, rx, ry, rz;
        if (sscanf(buffer, "POS,%f,%f,%f,%f,%f,%f", &gx, &gy, &gz, &rx, &ry, &rz) == 6) {
            CMatrix* tMat = GetEntityMatrix(activeTargetPed);
            if (tMat) {
                tMat->pos.x = basePos.x + gx;
                tMat->pos.y = basePos.y + gy;
                tMat->up.z  = sinf(rx);
                tMat->at.z  = cosf(rx);
            }
        }
    }
}

extern "C" void OnModLoad() {
    pGameLib = aml->GetLib("libGTASA.so");
    if (!pGameLib) return;

    InitUDP();

    uintptr_t symFindPlayer = aml->GetSym(pGameLib, "_Z13FindPlayerPedi");
    if (symFindPlayer != 0) SET_TO(FindPlayerPed, symFindPlayer);

    uintptr_t symProcess = aml->GetSym(pGameLib, "_ZN5CGame7ProcessEv");
    if (symProcess != 0) HOOK(ProcessGame, symProcess);
}
