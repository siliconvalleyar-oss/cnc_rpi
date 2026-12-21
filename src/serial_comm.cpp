#include "serial_comm.h"
#include <fcntl.h>
#include <unistd.h>
#include <termios.h>
#include <cstring>
#include <errno.h>
#include <iostream>
#include <chrono>
#include <thread>

// --- Constantes del protocolo ncSender ---
static const uint8_t CMD_SOFT_RESET = 0x18;   // Ctrl+X, soft reset
static const uint8_t CMD_STATUS_POLL = '?';   // Status request
static const uint8_t CMD_FEED_HOLD = '!';     // Feed hold
static const uint8_t CMD_RESUME = '~';        // Resume from hold

// Timeout para respuestas (ms)
static const uint32_t RESPONSE_TIMEOUT_MS = 1000;
static const uint32_t STATUS_POLL_INTERVAL_MS = 100;

// --- Helper: escribir byte con reintentos (usado en init) ---
bool write_with_retry(int fd, uint8_t byte, uint32_t retries = 3) {
    for (uint32_t r = 0; r < retries; r++) {
        ssize_t n = write(fd, &byte, 1);
        if (n == 1) return true;
        usleep(1000); // 1ms delay entre reintentos
    }
    return false;
}

// --- Helper: quitar caracteres especificos de una string (evita conflicto con 'remove' de stdio) ---
static std::string remove_chars(const std::string& src, char ch) {
    std::string result;
    result.reserve(src.size());
    for (size_t i = 0; i < src.size(); i++) {
        if (src[i] != ch) result += src[i];
    }
    return result;
}

// --- parsear reporte de estado ---
// Usa StatusReportData definido en serial_comm.h
static StatusReportData parse_status_report(const std::string& report) {
    StatusReportData sr;
    sr.status_text = "";
    sr.mpos = "0,0,0";
    sr.wpos = "0,0,0";
    sr.wco = "0,0,0";
    sr.fs = "";
    sr.tool = "0";
    sr.pin_state = "";
    sr.line_num = "";
    sr.gc_modes = "";

    // Extraer contenido entre < y >
    size_t start = report.find('<');
    size_t end = report.find('>');
    if (start == std::string::npos || end == std::string::npos) return sr;

    std::string content = report.substr(start + 1, end - start - 1);

    // Parsear campos separados por |
    size_t pos = 0;
    while (pos < content.size()) {
        size_t next_pipe = content.find('|', pos);
        std::string field = (next_pipe == std::string::npos) ? content.substr(pos) : content.substr(pos, next_pipe - pos);
        pos = (next_pipe == std::string::npos) ? content.size() : next_pipe + 1;

        size_t colon = field.find(':');
        if (colon == std::string::npos) continue;

        std::string key = field.substr(0, colon);
        std::string value = field.substr(colon + 1);

        if (key == "Status") sr.status_text = value;
        else if (key == "MPos") sr.mpos = value;
        else if (key == "WPos") sr.wpos = value;
        else if (key == "WCO") sr.wco = value;
        else if (key == "FS") sr.fs = value;
        else if (key == "T") sr.tool = value;
        else if (key == "Pn") sr.pin_state = value;
        else if (key == "Ln") sr.line_num = value;
        else if (key == "GC") sr.gc_modes = value;
    }

    return sr;
}

// --- Constructor/Destructor ---
SerialComm::SerialComm() : fd(-1), baud_rate(B115200), initialized(false) {}

SerialComm::~SerialComm() {
    close();
}

// --- Abrir puerto serial ---
bool SerialComm::open(const char* port, int baud_rate) {
    this->baud_rate = baud_rate;
    fd = ::open(port, O_RDWR | O_NOCTTY);  // Removed O_NDELAY para bloqueo proper
    if (fd < 0) {
        std::cerr << "Serial: no se pudo abrir " << port << ": " << strerror(errno) << std::endl;
        return false;
    }

    // Configurar términoserial
    struct termios tty;
    memset(&tty, 0, sizeof tty);

    if (tcgetattr(fd, &tty) != 0) {
        std::cerr << "Serial: error tcgetattr: " << strerror(errno) << std::endl;
        ::close(fd);
        fd = -1;
        return false;
    }

    // Configurar baud rate
    cfsetispeed(&tty, baud_rate);
    cfsetospeed(&tty, baud_rate);

    // 8N1 (8 datos, sin paridad, 1 bit de parada)
    tty.c_cflag &= ~PARENB;        // No parity
    tty.c_cflag &= ~CSTOPB;        // 1 bit de parada
    tty.c_cflag &= ~CSIZE;
    tty.c_cflag |= CS8;            // 8 bits de datos

    // Enable receiver, ignore modem status lines
    tty.c_cflag |= (CREAD | CLOCAL);

    // Disable hardware flow control
    tty.c_cflag &= ~CRTSCTS;

    // Non-canonical mode
    tty.c_lflag &= ~(ICANON | ECHO | ECHOE | ISIG);

    // Input processing
    tty.c_iflag &= ~(IGNBRK | BRKINT | PARMRK | ISTRIP | INLCR | IGNCR | ICRNL | IXON);

    // Output processing
    tty.c_oflag &= ~OPOST;

    // Timeouts: read timeout de 100ms
    tty.c_cc[VMIN] = 0;   // Non-blocking: return immediately if no data
    tty.c_cc[VTIME] = 10; // Timeout de 1 decimos de segundo (100ms)

    if (tcsetattr(fd, TCSANOW, &tty) != 0) {
        std::cerr << "Serial: error tcsetattr: " << strerror(errno) << std::endl;
        ::close(fd);
        fd = -1;
        return false;
    }

    // Flush buffers
    tcflush(fd, TCIFLUSH);

    this->port = port;
    initialized = true;
    std::cerr << "Serial: " << port << " abierto a " << baud_rate << " baud" << std::endl;

    // Ejecutar secuencia de inicialización ncSender
    return init_ncsender_protocol();
}

// Cerrar puerto serial
void SerialComm::close() {
    if (fd >= 0) {
        ::close(fd);
        fd = -1;
    }
    initialized = false;
}

// Verificar si el puerto está abierto
bool SerialComm::isOpen() const {
    return fd >= 0;
}

// Escribir datos
size_t SerialComm::write(const uint8_t* data, size_t length) {
    if (fd < 0) return 0;
    ssize_t n = ::write(fd, data, length);
    if (n < 0) {
        std::cerr << "Serial: error writing: " << strerror(errno) << std::endl;
        return 0;
    }
    return (size_t)n;
}

// Leer datos
size_t SerialComm::read(uint8_t* buffer, size_t length) {
    if (fd < 0) return 0;
    ssize_t n = ::read(fd, buffer, length);
    if (n < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) return 0;
        std::cerr << "Serial: error reading: " << strerror(errno) << std::endl;
        return 0;
    }
    return (size_t)n;
}

// Escribir un solo byte
bool SerialComm::writeByte(uint8_t byte) {
    return write(&byte, 1) == 1;
}

// Enviar comando con terminador newline (para la mayoría de comandos ncSender)
bool SerialComm::sendCommand(const char* command) {
    if (!command) return false;
    std::string cmd(command);
    cmd += '\n';
    return write(reinterpret_cast<const uint8_t*>(cmd.c_str()), cmd.size()) == cmd.size();
}

// Enviar byte sin newline (para comandos en tiempo real: !, ~, \x18)
bool SerialComm::sendByte(uint8_t byte) {
    return writeByte(byte);
}

// Vaciar buffer de entrada
void SerialComm::flush() {
    if (fd >= 0) {
        tcflush(fd, TCIFLUSH);
    }
}

// Verificar si hay datos disponibles con timeout (ms)
bool SerialComm::available(uint32_t timeout_ms) {
    if (fd < 0) return false;

    struct timeval tv;
    fd_set fds;
    FD_ZERO(&fds);
    FD_SET(fd, &fds);

    tv.tv_sec = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;

    int ret = select(fd + 1, &fds, NULL, NULL, &tv);
    return ret > 0;
}

// Escribir línea con newline al final
bool SerialComm::writeln(const char* data) {
    if (!data) return false;
    std::string line(data);
    line += '\n';
    return write(reinterpret_cast<const uint8_t*>(line.c_str()), line.size()) == line.size();
}

// --- Secuencia de inicialización ncSender ---

// Secuencia de inicialización completa para compatibilidad con ncSender
bool SerialComm::init_ncsender_protocol() {
    std::cerr << "Serial: Iniciando secuencia de protocolo ncSender..." << std::endl;

    // 1. Enviar soft reset inmediatamente después de conectar (\x18)
    // Este es el primer comando que ncSender envía al conectar
    if (!write_with_retry(fd, CMD_SOFT_RESET)) {
        std::cerr << "Serial: ERROR enviando soft reset inicial" << std::endl;
        return false;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(50));

    // 2. Leer respuesta del soft reset
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    flush();

    // 3. Enviar $G (ver modos de G-code)
    if (!sendCommand("$G")) {
        std::cerr << "Serial: ERROR enviando $G" << std::endl;
        return false;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // 4. Enviar $# (ver parámetros)
    if (!sendCommand("$#")) {
        std::cerr << "Serial: ERROR enviando $#" << std::endl;
        return false;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // 5. Enviar $$ (ver todas las configuraciones)
    if (!sendCommand("$$")) {
        std::cerr << "Serial: ERROR enviando $$" << std::endl;
        return false;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    // 6. Enviar $N0 (establecer número de línea inicial en 0)
    if (!sendCommand("$N0")) {
        std::cerr << "Serial: ERROR enviando $N0" << std::endl;
        return false;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    std::cerr << "Serial: Protocolo ncSender inicializado correctamente" << std::endl;
    return true;
}

// Enviar un comando y esperar respuesta con reporte de estado
// Retorna el reporte de estado parseado o vacío si hay timeout
StatusReportData SerialComm::sendCommandWithStatus(const char* command) {
    StatusReportData sr;

    if (!sendCommand(command)) {
        std::cerr << "Serial: ERROR sending command: " << command << std::endl;
        return sr;
    }

    // Esperar respuesta
    auto start = std::chrono::steady_clock::now();
    std::string response;

    while (true) {
        auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start).count();
        if (elapsed > RESPONSE_TIMEOUT_MS) {
            std::cerr << "Serial: TIMEOUT esperando respuesta a: " << command << std::endl;
            return sr;  // Retornar vacío en timeout
        }

        if (available(50)) {
            uint8_t byte;
            if (read(&byte, 1) > 0) {
                response += static_cast<char>(byte);
                // Verificar si la línea terminó
                if (byte == '\n') break;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return extract_status_from_response(response);
}

// Extract status from response string
// Buscar reportes <Status:...> inline o respuestas simples "ok"
StatusReportData SerialComm::extract_status_from_response(const std::string& response) {
    StatusReportData sr;

    // Limpiar respuesta - quitar newlines y retornos de carro
    std::string clean = response;
    // Remover newlines manualmente para evitar conflicto con 'remove' de stdio
    clean = remove_chars(clean, '\n');
    clean = remove_chars(clean, '\r');

    // Buscar reporte de estado con formato <Status:...>
    if (clean.find("<") != std::string::npos) {
        size_t start = clean.find('<');
        size_t end = clean.find('>');
        if (start != std::string::npos && end != std::string::npos) {
            std::string status_report = clean.substr(start, end - start + 1);
            return parse_status_report(status_report);
        }
    }

    // Reporte simple "ok" o "error:..."
    if (clean == "ok" || clean == "OK") {
        sr.status_text = "ok";
        return sr;
    } else if (clean.rfind("error:", 0) == 0) {
        sr.status_text = clean;
        return sr;
    }

    // Otra respuesta - guardar en status_text
    sr.status_text = clean;
    return sr;
}

// --- Comandos del protocolo ncSender ---

// Enviar soft reset (Ctrl+X \x18)
bool SerialComm::send_soft_reset() {
    return writeByte(CMD_SOFT_RESET);
}

// Solicitar estado actual del controlador
StatusReportData SerialComm::request_status() {
    return sendCommandWithStatus("?");
}

// Solicitar todos los parámetros $#
StatusReportData SerialComm::request_parameters() {
    return sendCommandWithStatus("$#");
}

// Solicitar todas las configuraciones $$
StatusReportData SerialComm::request_settings() {
    return sendCommandWithStatus("$$");
}

// Solicitar modos G-code $G
StatusReportData SerialComm::request_gcode_modes() {
    return sendCommandWithStatus("$G");
}

// Ejecutar homing ($H)
bool SerialComm::send_homing() {
    return sendCommand("$H");
}

// Jogging: $J=X Y Z F<feed>
bool SerialComm::send_jog(char axis, int distance, int feed) {
    char cmd[32];
    snprintf(cmd, sizeof(cmd), "$J=%c%d F%d", axis, distance, feed);
    return sendCommand(cmd);
}

// Feed hold (!)
bool SerialComm::send_feed_hold() {
    return sendByte(CMD_FEED_HOLD);
}

// Resume from hold (~)
bool SerialComm::send_resume() {
    return sendByte(CMD_RESUME);
}

// M-code commands
bool SerialComm::send_mcode(int mcode, int value) {
    char cmd[32];
    if (value > 0) {
        snprintf(cmd, sizeof(cmd), "M%d S%d", mcode, value);
    } else {
        snprintf(cmd, sizeof(cmd), "M%d", mcode);
    }
    return sendCommand(cmd);
}

// G-code commands
bool SerialComm::send_gcode(const char* gcode) {
    if (!gcode) return false;
    std::string cmd(gcode);
    if (cmd.find('\n') == std::string::npos) {
        cmd += '\n';
    }
    return write(reinterpret_cast<const uint8_t*>(cmd.c_str()), cmd.size()) == cmd.size();
}

// G54-G59 work offsets
bool SerialComm::select_work_offset(int offset) {
    if (offset < 1 || offset > 6) return false;
    char cmd[16];
    snprintf(cmd, sizeof(cmd), "G5%d", offset);
    return sendCommand(cmd);
}

// G90/Absolute, G91/Incremental
bool SerialComm::set_absolute_positioning() {
    return sendCommand("G90");
}

bool SerialComm::set_incremental_positioning() {
    return sendCommand("G91");
}

// G43 Tool length offset
bool SerialComm::set_tool_length_offset() {
    return sendCommand("G43");
}

// G49 Cancel tool length offset
bool SerialComm::cancel_tool_length_offset() {
    return sendCommand("G49");
}

// Configurar unidad ($13 = 0 mm, $13 = 1 inches)
bool SerialComm::set_units_mm() {
    return sendCommand("$13=0");
}

bool SerialComm::set_units_inches() {
    return sendCommand("$13=1");
}