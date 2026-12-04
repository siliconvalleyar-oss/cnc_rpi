/**
 * @file MachineLimits.cpp
 * @brief Lectura y escritura de limits.json.
 *
 * @details El JSON se arma a mano: el header nlohmann/json.hpp del proyecto es
 * un placeholder y dump() devuelve "{}". La lectura busca cada clave como texto
 * y tolera que falte, para poder arrancar con un archivo viejo o incompleto.
 */

#include "machine_limits.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>

namespace cnc {

namespace {

/** @brief Busca `"clave"` y devuelve el texto que sigue a los dos puntos. */
const char* find_value(const std::string& json, const char* key) {
    const std::string pattern = std::string("\"") + key + "\"";
    const size_t pos = json.find(pattern);
    if (pos == std::string::npos) {
        return nullptr;
    }
    const size_t colon = json.find(':', pos + pattern.size());
    if (colon == std::string::npos) {
        return nullptr;
    }
    size_t start = colon + 1;
    while (start < json.size() &&
           (json[start] == ' ' || json[start] == '\t' ||
            json[start] == '\n' || json[start] == '\r')) {
        ++start;
    }
    return json.c_str() + start;
}

int read_int(const std::string& json, const char* key, int fallback) {
    const char* value = find_value(json, key);
    return value ? std::atoi(value) : fallback;
}

double read_double(const std::string& json, const char* key, double fallback) {
    const char* value = find_value(json, key);
    return value ? std::atof(value) : fallback;
}

bool read_bool(const std::string& json, const char* key, bool fallback) {
    const char* value = find_value(json, key);
    if (!value) {
        return fallback;
    }
    return std::strncmp(value, "true", 4) == 0;
}

}  // namespace

bool limits_load(MachineLimits& out, const char* path) {
    std::ifstream in(path);
    if (!in) {
        return false;
    }
    std::string json((std::istreambuf_iterator<char>(in)),
                     std::istreambuf_iterator<char>());
    if (json.empty()) {
        return false;
    }

    out.calibrated = read_bool(json, "calibrado", false);
    out.travel_steps = read_int(json, "recorrido", 0);
    out.left_step = read_int(json, "tope_izquierdo", 0);
    out.origin_step = read_int(json, "origen_pasos", 0);
    out.steps_per_mm = read_double(json, "steps_per_mm", 0.0);

    // El tope izquierdo se guarda como distancia positiva en archivos viejos.
    if (out.left_step > 0 && out.travel_steps == 0) {
        out.travel_steps = out.left_step;
        out.left_step = -out.left_step;
    }
    return true;
}

bool limits_save(const MachineLimits& limits, const char* path) {
    std::ofstream out(path);
    if (!out) {
        std::printf("Error: no se pudo escribir %s\n", path);
        return false;
    }

#ifndef VERSION
#define VERSION "dev"
#endif
    out << "{\n";
    out << "    \"version\": \"" << VERSION << "\",\n";
    out << "    \"calibrado\": " << (limits.calibrated ? "true" : "false")
        << ",\n";
    out << "    \"origen\": \"derecho\",\n";
    out << "    \"tope_derecho\": 0,\n";
    out << "    \"tope_izquierdo\": " << limits.left_step << ",\n";
    out << "    \"recorrido\": " << limits.travel_steps << ",\n";
    out << "    \"origen_pasos\": " << limits.origin_step << ",\n";
    out << "    \"steps_per_mm\": " << limits.steps_per_mm << ",\n";
    if (limits.steps_per_mm > 0.0) {
        out << "    \"recorrido_mm\": "
            << limits.travel_steps / limits.steps_per_mm << ",\n";
    }
    out << "    \"gpio_derecho\": 4,\n";
    out << "    \"gpio_izquierdo\": 19\n";
    out << "}\n";

    out.close();
    if (!out) {
        std::printf("Error: falló la escritura de %s\n", path);
        return false;
    }
    std::printf("Guardado: %s\n", path);
    return true;
}

}  // namespace cnc
