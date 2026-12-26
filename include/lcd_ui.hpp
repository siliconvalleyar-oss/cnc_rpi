#ifndef LCD_UI_HPP
#define LCD_UI_HPP

class St7920Lcd;

// Interfaz de la pantalla RepRapDiscount: pantalla de estado y menu navegable
// con el encoder (click = siguiente item, giro = ejecutar seleccion).
void lcd_ui_init(St7920Lcd* lcd);
void lcd_ui_input(int delta, bool click);
void lcd_ui_render();

#endif // LCD_UI_HPP
