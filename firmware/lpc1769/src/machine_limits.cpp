/**
 * @file machine_limits.cpp
 * @brief Persistencia de la calibración en la flash del LPC1769 (IAP).
 *
 * @details La imagen del firmware termina en 0x78000 (ver lpc1769.ld); el
 * sector 29 se borra y reescribe con una página de 256 bytes que contiene
 * MachineLimits más un magic y un checksum de suma.
 */

#include "machine_limits.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "lpc176x.h"

namespace cnc {

namespace {

constexpr uint32_t kSector = 29;
constexpr uint32_t kSectorAddress = 0x00078000u;
constexpr uint32_t kPageSize = 256;
constexpr uint32_t kMagic = 0x4C434E43u;  // "CNCL"

struct StoredLimits {
    uint32_t magic;
    uint32_t calibrated;
    int32_t travel_steps;
    int32_t left_step;
    int32_t origin_step;
    uint32_t steps_per_mm_bits;
    uint32_t checksum;
};

static_assert(sizeof(StoredLimits) == 28, "StoredLimits debe caber sin padding");

uint32_t stored_checksum(const StoredLimits& stored) {
    const uint32_t* words = reinterpret_cast<const uint32_t*>(&stored);
    uint32_t sum = 0;
    constexpr size_t kWords = sizeof(StoredLimits) / sizeof(uint32_t);
    for (size_t i = 0; i + 1 < kWords; ++i) {
        sum += words[i];
    }
    return sum;
}

uint32_t double_to_bits(double value) {
    const float as_float = static_cast<float>(value);
    uint32_t bits = 0;
    std::memcpy(&bits, &as_float, sizeof(bits));
    return bits;
}

double bits_to_double(uint32_t bits) {
    float as_float = 0.0F;
    std::memcpy(&as_float, &bits, sizeof(bits));
    return static_cast<double>(as_float);
}

using IapEntry = void (*)(uint32_t*, uint32_t*);

void iap_call(uint32_t* command, uint32_t* result) {
    const auto entry = reinterpret_cast<IapEntry>(LPC_IAP_ENTRY);
    entry(command, result);
}

bool iap_prepare() {
    uint32_t command[5] = {LPC_IAP_CMD_PREPARE, kSector, kSector, 0, 0};
    uint32_t result[5] = {0, 0, 0, 0, 0};
    iap_call(command, result);
    return result[0] == LPC_IAP_SUCCESS;
}

bool iap_erase() {
    uint32_t command[5] = {LPC_IAP_CMD_ERASE, kSector, kSector, 0, 0};
    uint32_t result[5] = {0, 0, 0, 0, 0};
    iap_call(command, result);
    return result[0] == LPC_IAP_SUCCESS;
}

bool iap_copy(const uint32_t* source) {
    uint32_t command[5] = {
        LPC_IAP_CMD_COPY,
        kSectorAddress,
        reinterpret_cast<uint32_t>(source),
        kPageSize,
        0,
    };
    uint32_t result[5] = {0, 0, 0, 0, 0};
    iap_call(command, result);
    return result[0] == LPC_IAP_SUCCESS;
}

}  // namespace

bool limits_load(MachineLimits& out) {
    const auto* stored =
        reinterpret_cast<const StoredLimits*>(kSectorAddress);

    if (stored->magic != kMagic || stored->checksum != stored_checksum(*stored)) {
        return false;
    }

    out.calibrated = stored->calibrated != 0;
    out.travel_steps = stored->travel_steps;
    out.left_step = stored->left_step;
    out.origin_step = stored->origin_step;
    out.steps_per_mm = bits_to_double(stored->steps_per_mm_bits);
    return true;
}

bool limits_save(const MachineLimits& limits) {
    static uint32_t page[kPageSize / sizeof(uint32_t)]
        __attribute__((aligned(kPageSize)));

    for (size_t i = 0; i < kPageSize / sizeof(uint32_t); ++i) {
        page[i] = 0xFFFFFFFFu;
    }

    StoredLimits stored{};
    stored.magic = kMagic;
    stored.calibrated = limits.calibrated ? 1u : 0u;
    stored.travel_steps = limits.travel_steps;
    stored.left_step = limits.left_step;
    stored.origin_step = limits.origin_step;
    stored.steps_per_mm_bits = double_to_bits(limits.steps_per_mm);
    stored.checksum = stored_checksum(stored);
    std::memcpy(page, &stored, sizeof(stored));

    __asm volatile("cpsid i" ::: "memory");
    const bool ok = iap_prepare() && iap_erase() && iap_prepare() &&
                    iap_copy(page);
    __asm volatile("cpsie i" ::: "memory");

    if (ok) {
        std::printf("Guardado: limites en flash (sector %u).\n",
                    static_cast<unsigned>(kSector));
    } else {
        std::printf("Error: no se pudo escribir la calibracion en flash.\n");
    }
    return ok;
}

}  // namespace cnc
