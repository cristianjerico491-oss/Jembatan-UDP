#include <mod/amlmod.h>
#include <mod/logger.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include <cstring>
#include <cstdio>

MYMOD(net.user.godotphysics, GodotPhysicsBridge, 1.0, User)

int sockfd = -1;
struct sockaddr_in godotAddr;
uintptr_t pGameLib = 0;

// Struktur dasar CPlaceable & CEntity di GTA SA Android (32-bit)
struct CVector { float x, y, z; };
struct CMatrix {
    CVector right; uint32_t pad1;
    CVector up;    uint32_t pad2;
    CVector at;    uint32_t pad3;
    CVector pos;   uint32_t pad4;
};

// Fungsi ambil pointer Player (CJ)
void* (*FindPlayerPed)(int playerId);

void InitUDP() {
    sockfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (sockfd < 0) return;

    // Set non-blocking supaya GTA SA tidak lag/freeze jika Godot belum aktif
    int flags = fcntl(sockfd, F_GETFL, 0);
    fcntl(sockfd, F_SETFL, flags | O_NONBLOCK);

    memset(&godotAddr, 0, sizeof(godotAddr));
    godotAddr.sin_family = AF_INET;
    godotAddr.sin_port = htons(8888);
    inet_pton(AF_INET, "127.0.0.1", &godotAddr.sin_addr);
}

// Hook sederhana pada fungsi Game Process (berjalan tiap frame)
void (*ProcessGame)();
void HookOf_ProcessGame() {    
    ProcessGame();

    if (sockfd < 0 || !FindPlayerPed) return;
    void* player = FindPlayerPed(-1);
    if (!player) return;

    // Kirim paket ping/gaya dorong uji coba ke Godot
    const char* msg = "HIT,0.0,0.0,0.2";
    sendto(sockfd, msg, strlen(msg), 0, (struct sockaddr*)&godotAddr, sizeof(godotAddr));

    // Terima balasan koordinat dari Godot: "POS,x,y,z,rx,ry,rz"
    char buffer[128];
    socklen_t len = sizeof(godotAddr);
    int n = recvfrom(sockfd, buffer, sizeof(buffer) - 1, 0, (struct sockaddr*)&godotAddr, &len);
    if (n > 0) {
        buffer[n] = '\0';
        float gx, gy, gz, rx, ry, rz;
        if (sscanf(buffer, "POS,%f,%f,%f,%f,%f,%f", &gx, &gy, &gz, &rx, &ry, &rz) == 6) {
            // Ambil matriks posisi Player/NPC untuk pengujian sinkronisasi
            CMatrix* mat = *(CMatrix**)((uintptr_t)player + 0x14);
            if (mat) {
                // Contoh: geser posisi objek uji relatif terhadap titik awal
                // (Nanti diganti pointer CPed NPC target)
            }
        }
    }
}

extern "C" void OnModLoad() {
    logger->SetTag("GodotPhysics");
    pGameLib = aml->GetLib("libGTASA.so");
    if (!pGameLib) return;

    InitUDP();
    SET_TO(FindPlayerPed, aml->GetSym(pGameLib, "_Z13FindPlayerPedi"));
    HOOKPLT(ProcessGame, aml->GetSym(pGameLib, "_ZN5CGame7ProcessEv"));
    logger->Info("Jembatan UDP ke Godot 127.0.0.1:8888 aktif!");
}
