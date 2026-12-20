#include <reg51.h>

/* ============================================================
   Pin assignments and hardware masks
   ============================================================ */
#define BUTTON_BIT      0x01   /* active-low button on P0.0 */
#define HEARTBEAT_BIT   0x20   /* P3.5 - software heartbeat LED */
#define TICK_BIT        0x40   /* P3.6 - 1 ms tick indicator */
#define REACT_LED_BIT   0x80   /* P3.7 - "GO!" reaction LED */

#define LCD_PORT        P1
#define LCD_RS          0x01   /* P2.0 */
#define LCD_RW          0x02   /* P2.1 */
#define LCD_E           0x04   /* P2.2 */

/* Button state machine */
enum {
    BTN_RELEASED,
    BTN_PRESSED,
    BTN_DEBOUNCE
};

/* Button event codes returned by poll_button() */
enum {
    EVT_NONE,
    EVT_PRESS,
    EVT_RELEASE
};

/* Main application states */
enum {
    ST_IDLE,
    ST_ARMED,
    ST_DELAY,
    ST_REACT,
    ST_HOLD
};

/* Fixed messages stored in code memory */
char code msg_press[]    = "Press to start";
char code msg_getready[] = "Get ready...";
char code msg_toosoon[]  = "Too soon!";
char code msg_go[]       = "GO!";
char code msg_tooslow[]  = "Too slow!";
char code msg_time[]     = "Time: ";
char code msg_best[]     = "Best: ";
char code msg_dashes[]   = "----";
char code msg_ms[]       = " ms";

/* Global 1 ms counter - protected by disabling Timer 0 interrupt */
volatile unsigned int ms_ticks = 0;

/* ------------------------------------------------------------
   Timer 0 helpers - 1 ms tick @ 12 MHz crystal
   ------------------------------------------------------------ */
void reload_timer0(void)
{
    TH0 = 0xFC;
    TL0 = 0x16;   /* reload 64534 = 0xFC16 */
}

/* Timer 0 ISR */
void timer0_isr(void) interrupt 1
{
    TH0 = 0xFC;          /* reload immediately, no call inside ISR */
    TL0 = 0x16;   /* reload 64534 = 0xFC16 */
    ms_ticks++;
    P3 ^= TICK_BIT;      /* toggle tick pin for scope / debug */
}

/* Safe read of the millisecond counter */
unsigned int millis(void)
{
    unsigned int snapshot;

    ET0 = 0;             /* freeze the counter briefly */
    snapshot = ms_ticks;
    ET0 = 1;
    return snapshot;
}

/* Return non-zero when 'duration' ms have elapsed since 'start' */
unsigned char time_expired(unsigned int start, unsigned int duration)
{
    return (unsigned int)(millis() - start) >= duration;
}

/* Busy-wait used only during LCD power-up sequence */
void delay_ms(unsigned int ms)
{
    unsigned int t0 = millis();
    while (!time_expired(t0, ms))
        ;
}

/* ============================================================
   LCD low-level routines (HD44780 compatible, 8-bit mode)
   ============================================================ */
void lcd_strobe(void)
{
    P2 |= LCD_E;
    P2 &= ~LCD_E;
}

/* Wait until the busy flag (D7) clears */
void lcd_wait_busy(void)
{
    unsigned char bf;

    LCD_PORT = 0xFF;     /* data port -> input */
    P2 &= ~LCD_RS;
    P2 |= LCD_RW;

    do {
        P2 |= LCD_E;
        bf = LCD_PORT;
        P2 &= ~LCD_E;
    } while (bf & 0x80);

    P2 &= ~LCD_RW;
}

/* Write a command without checking busy (used only in init) */
void lcd_put_cmd_raw(unsigned char cmd)
{
    P2 &= ~(LCD_RS | LCD_RW);
    LCD_PORT = cmd;
    lcd_strobe();
}

/* Normal command write (waits for busy first) */
void lcd_put_cmd(unsigned char cmd)
{
    lcd_wait_busy();
    lcd_put_cmd_raw(cmd);
}

/* Write one data byte (character) - called only from lcd_string() */
void lcd_data(unsigned char ch)
{
    lcd_wait_busy();
    P2 |= LCD_RS;
    LCD_PORT = ch;
    lcd_strobe();
}

/* Full LCD initialisation sequence */
void lcd_setup(void)
{
    P2 &= ~LCD_E;
    delay_ms(40);

    lcd_put_cmd_raw(0x38);   /* function set - first try */
    delay_ms(5);
    lcd_put_cmd_raw(0x38);   /* second try */
    delay_ms(2);

    lcd_put_cmd(0x38);       /* 8-bit, 2 lines, 5x8 font */
    lcd_put_cmd(0x0C);       /* display on, cursor off, blink off */
    lcd_put_cmd(0x06);       /* entry mode: increment, no shift */
    lcd_put_cmd(0x01);       /* clear display */
}

/* Write a null-terminated string by walking a pointer through it */
void lcd_string(const char *s)
{
    while (*s) {
        lcd_data(*s);
        s++;
    }
}

/* Print n as exactly 4 digits with leading zeros */
void lcd_number(unsigned int n)
{
    char buffer[5];
    char *p = buffer;

    *p++ = (n / 1000)       + '0';
    *p++ = ((n / 100) % 10) + '0';
    *p++ = ((n / 10)  % 10) + '0';
    *p++ = (n % 10)         + '0';
    *p   = '\0';

    lcd_string(buffer);
}

/* ============================================================
   Debounced button reader
   Returns EVT_PRESS on the falling edge, EVT_RELEASE after
   the button has been released and 20 ms of silence.
   ============================================================ */
unsigned char poll_button(void)
{
    static unsigned char btn_state = BTN_RELEASED;
    static unsigned int  debounce_t;
    unsigned char pressed = ((P0 & BUTTON_BIT) == 0);
    unsigned char event   = EVT_NONE;

    switch (btn_state) {
    case BTN_RELEASED:
        if (pressed) {
            event     = EVT_PRESS;
            btn_state = BTN_PRESSED;
        }
        break;

    case BTN_PRESSED:
        if (!pressed) {
            debounce_t = millis();
            btn_state  = BTN_DEBOUNCE;
        }
        break;

    case BTN_DEBOUNCE:
        if (pressed) {
            btn_state = BTN_PRESSED;          /* bounce - go back */
        } else if (time_expired(debounce_t, 20)) {
            event     = EVT_RELEASE;
            btn_state = BTN_RELEASED;
        }
        break;
    }
    return event;
}

/* ------------------------------------------------------------
   Display helpers
   ------------------------------------------------------------ */
void lcd_line1(const char *msg)
{
    lcd_put_cmd(0x01);       /* clear + home */
    lcd_string(msg);
}

void lcd_show_best(unsigned int best_ms)
{
    lcd_put_cmd(0xC0);       /* second line */
    lcd_string(msg_best);
    if (best_ms == 10000) {
        lcd_string(msg_dashes);
    } else {
        lcd_number(best_ms);
    }
    lcd_string(msg_ms);
}

/* ============================================================
   Main application
   ============================================================ */
void main(void)
{
    unsigned char app_state = ST_IDLE;
    unsigned char btn_evt;
    unsigned char randseed  = 0;          /* free-running random seed */

    unsigned int best_time  = 10000;      /* 10000 means "no score yet" */
    unsigned int t_start    = 0;
    unsigned int heartbeat  = 0;
    unsigned int wait_ms    = 0;
    unsigned int hold_ms    = 0;
    unsigned int reaction;

    /* Hardware init */
    P0 |= BUTTON_BIT;                     /* enable internal pull-up */
    P3 &= ~(HEARTBEAT_BIT | TICK_BIT | REACT_LED_BIT);

    TMOD = (TMOD & 0xF0) | 0x01;          /* Timer 0 mode 1 */
    reload_timer0();
    ET0  = 1;
    EA   = 1;
    TR0  = 1;

    lcd_setup();
    lcd_line1(msg_press);
    lcd_show_best(best_time);
    heartbeat = millis();

    /* Main loop - never returns */
    while (1) {
        btn_evt = poll_button();

        switch (app_state) {

        case ST_IDLE:
            randseed++;                   /* seed only in start state */
            if (btn_evt == EVT_PRESS)
                app_state = ST_ARMED;
            break;

        case ST_ARMED:
            if (btn_evt == EVT_RELEASE) {
                /* random delay 1000 ... 3999 ms */
                wait_ms = 1000 + (unsigned int)
                          (((unsigned long)randseed * 3000UL) / 255);
                lcd_line1(msg_getready);
                t_start   = millis();
                app_state = ST_DELAY;
            }
            break;

        case ST_DELAY:
            if (btn_evt == EVT_PRESS) {
                lcd_line1(msg_toosoon);
                t_start   = millis();
                hold_ms   = 2000;
                app_state = ST_HOLD;
            } else if (time_expired(t_start, wait_ms)) {
                lcd_line1(msg_go);
                t_start   = millis();
                P3 |= REACT_LED_BIT;      /* turn reaction LED on */
                app_state = ST_REACT;
            }
            break;

        case ST_REACT:
            reaction = millis() - t_start;
            if (btn_evt == EVT_PRESS || reaction >= 9999) {
                P3 &= ~REACT_LED_BIT;     /* LED off */

                if (reaction >= 9999) {
                    lcd_line1(msg_tooslow);
                    hold_ms = 2000;
                } else {
                    if (reaction < best_time)
                        best_time = reaction;

                    lcd_line1(msg_time);
                    lcd_number(reaction);
                    lcd_string(msg_ms);
                    lcd_show_best(best_time);
                    hold_ms = 3000;
                }
                t_start   = millis();
                app_state = ST_HOLD;
            }
            break;

        case ST_HOLD:
            if (time_expired(t_start, hold_ms)) {
                lcd_line1(msg_press);
                lcd_show_best(best_time);
                app_state = ST_IDLE;
            }
            break;
        }

        /* 2 Hz software heartbeat on P3.5 */
        if (time_expired(heartbeat, 250)) {
            heartbeat += 250;
            P3 ^= HEARTBEAT_BIT;
        }
    }
}
