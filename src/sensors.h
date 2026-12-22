#pragma once
#include "shared.h"
#include <string>

enum { S_CPU, S_GPU, S_SSD, S_COUNT };
constexpr int NO_TEMP = -1000, HIST = 60;

struct Reading { int load = -1; int temp = NO_TEMP; };
struct Snapshot {
    Reading r[S_COUNT];
    unsigned char hist[S_COUNT][HIST]{};   // нагрузка в %, последний элемент - самый свежий
    int count = 0;                         // сколько точек уже накоплено
    std::wstring name[S_COUNT];
    DWORD cpuErr = 0;                      // почему нет температуры процессора (0 = всё хорошо, ERROR_NOT_SUPPORTED = процессор её не отдаёт)
};

// поток датчиков: сам спит на экономном таймере, на паузе не просыпается совсем
void SensorsStart(HWND notify, UINT msg, int intervalMs);
void SensorsInterval(int ms);
void SensorsPause(bool pause);
void SensorsRetryCpu();                    // после ремонта: заново попробовать службу
void SensorsStop();
void SensorsGet(Snapshot& out);
void SensorsProbe(const wchar_t* file);    // разовая проверка датчиков в файл

// служба температуры процессора
int  ServiceMain_();
int  ServiceInstall();                     // нужен администратор: драйвер + служба
int  ServiceRemove(bool withDriver);
bool ServiceStartIfNeeded();
