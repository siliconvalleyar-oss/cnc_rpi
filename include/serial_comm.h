#ifndef _SERIAL_COMM_H_
#define _SERIAL_COMM_H_

#include <cstdint>
#include <string>
#include <chrono>

// Estructura para reportes de estado del protocolo ncSender
struct StatusReportData {
    std::string status_text;
    std::string mpos;      // Machine position
    std::string wpos;      // Work position
    std::string wco;       // Work coordinate offset
    std::string fs;        // Feed/spindle status
    std::string tool;      // Current tool
    std::string pin_state; // Pin state
    std::string line_num;  // Line number
    std::string gc_modes;  // G-code modes
};

// Forward declaration for protocol initialization
class SerialComm {
public:
    SerialComm();
    ~SerialComm();

    // Abrir puerto serial
    bool open(const char* port, int baud_rate);

    // Cerrar puerto serial
    void close();

    // Verificar si el puerto está abierto
    bool isOpen() const;

    // Escribir datos
    size_t write(const uint8_t* data, size_t length);

    // Leer datos
    size_t read(uint8_t* buffer, size_t length);

    // Escribir un solo byte
    bool writeByte(uint8_t byte);

    // Enviar comando con terminador newline (para la mayoría de comandos ncSender)
    bool sendCommand(const char* command);

    // Enviar byte sin newline (para comandos en tiempo real: !, ~, \x18)
    bool sendByte(uint8_t byte);

    // Vaciar buffer de entrada
    void flush();

    // Verificar si hay datos disponibles con timeout (ms)
    bool available(uint32_t timeout_ms);

    // Escribir línea con newline al final
    bool writeln(const char* data);

    // Comando homing ($H)
    bool send_homing();

    // Jogging: $J=X Y Z F<feed>
    bool send_jog(char axis, int distance, int feed);

    // Feed hold (!)
    bool send_feed_hold();

    // Resume from hold (~)
    bool send_resume();

    // M-code commands
    bool send_mcode(int mcode, int value);

    // G-code commands
    bool send_gcode(const char* gcode);

    // G54-G59 work offsets
    bool select_work_offset(int offset);

    // G90/Absolute, G91/Incremental
    bool set_absolute_positioning();
    bool set_incremental_positioning();

    // G43 Tool length offset
    bool set_tool_length_offset();
    bool cancel_tool_length_offset();

    // Configurar unidad ($13 = 0 mm, $13 = 1 inches)
    bool set_units_mm();
    bool set_units_inches();

    // Reportes de estado
    StatusReportData request_status();
    StatusReportData request_parameters();
    StatusReportData request_settings();
    StatusReportData request_gcode_modes();

    // Internal: send command and extract status
    StatusReportData sendCommandWithStatus(const char* command);

    // Soft reset (Ctrl+X \x18)
    bool send_soft_reset();

    // Secuencia de inicialización ncSender
    bool init_ncsender_protocol();

    // Extract status from response string
    StatusReportData extract_status_from_response(const std::string& response);

private:
    int fd;
    std::string port;
    int baud_rate;
    bool initialized;
};

#endif // _SERIAL_COMM_H_