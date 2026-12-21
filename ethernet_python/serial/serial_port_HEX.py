import RPi.GPIO as GPIO
import time

# Elige el pin GPIO al que conectaste la señal DTR
PIN_DTR = 17

# Configuración
GPIO.setmode(GPIO.BCM)          # Usa la numeración BCM (GPIO17, etc.)
GPIO.setup(PIN_DTR, GPIO.IN)    # Configura el pin como ENTRADA

print("Leyendo el estado de la línea DTR en GPIO", PIN_DTR)
print("Pulsa Ctrl+C para salir.\n")

try:
    while True:
        estado = GPIO.input(PIN_DTR)
        # La lógica puede invertirse según el dispositivo. Ajusta según veas.
        texto = "ACTIVO (HIGH)" if estado == GPIO.HIGH else "INACTIVO (LOW)"
        print(f"Estado DTR: {texto}")
        time.sleep(0.5)  # Comprueba cada medio segundo
except KeyboardInterrupt:
    print("\nSaliendo...")
finally:
    GPIO.cleanup()  # Libera los pines
