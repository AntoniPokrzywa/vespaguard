// backend_types.h – typy kolejki backendu (osobny plik, bo Arduino wstawia prototypy funkcji przed definicje w .ino).
#pragma once
#include <stdint.h>

enum BKind : uint8_t { B_REGISTER, B_HEALTH, B_EVENT };
struct BReq { BKind kind; uint8_t node; bool alert; uint8_t tries; };
