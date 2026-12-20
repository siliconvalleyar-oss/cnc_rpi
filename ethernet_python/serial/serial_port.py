import serial

# Abrir el puerto a la velocidad requerida
# Puedes usar /dev/ttyAMA0 o el enlace /dev/serial0
with serial.Serial('/dev/ttyAMA0', baudrate=112500, timeout=1) as ser:
    mensaje = "Hola desde Python\r\n"
    # Es importante codificar el string a bytes antes de enviarlo[reference:4]
    ser.write(mensaje.encode('utf-8'))
    print(f"Mensaje enviado: {mensaje.strip()}")
