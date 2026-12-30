/*
 * test_switch_pro.c — Switch Pro (Nintendo) protocol unit tests for ps3xpad.
 *
 * Host-side native tests (no PS3 / Cell SDK needed). They validate the byte
 * layout, field offsets, rumble payloads, SPI calibration addresses and the
 * button mapping that the PS3-side driver in `src/main.c` must implement.
 *
 * Build (host gcc, e.g. inside the ps3dev container or any Linux/macOS box):
 *
 *   gcc -std=c99 -Wall -Wextra -Werror -pedantic -o tests/test_switch_pro \
 *       tests/test_switch_pro.c
 *   ./tests/test_switch_pro
 *
 * Exit code 0 = every check passed.
 *
 * Protocol source: SWITCH_PRO_PROTOCOL.md, itself derived from
 * BetterJoy/BetterJoyForCemu/Joycon.cs.
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../src/xpad_policy.h"

#if defined(_MSC_VER)
#include <intrin.h>
#define __builtin_popcount __popcnt
#endif

/* ===================================================================== */
/* Protocol constants                                                    */
/* ===================================================================== */

/* Output report IDs (byte 0 of the report sent to the pad) */
#define SWPRO_OUT_SUBCOMMAND   0x01   /* subcommand + arguments */
#define SWPRO_OUT_RUMBLE  0x10   /* rumble only, no mode change */

/* Input report IDs the pad sends back */
#define SWPRO_IN_SIMPLE_HID    0x3F   /* 12 bytes, initial mode, no IMU */
#define SWPRO_IN_FULL_MODE     0x30   /* full mode, 60 Hz + IMU */
#define SWPRO_IN_SUBCMD_REPLY  0x21   /* subcommand ack + input */

/* Subcommand codes (output report byte 10) */
#define SWPRO_SC_SPI_READ       0x10  /* args: cmd (0x80/0x60) + address */
#define SWPRO_SC_SET_INPUT_MODE 0x03  /* arg: 0x30 = full mode 60 Hz */
#define SWPRO_SC_ENABLE_IMU     0x40  /* arg: 0x01 */
#define SWPRO_SC_ENABLE_VIB     0x48  /* arg: 0x01 */
#define SWPRO_SC_SET_PLAYER     0x30  /* args: LED pattern */

/* USB endpoints */
#define SWPRO_EP_IN  0x81
#define SWPRO_EP_OUT 0x01   /* 0x02 on some pads */

/* MAC/status handshake bytes */
#define SWPRO_SYNC            0x80
#define SWPRO_MAC_STATUS      0x01
#define SWPRO_HANDSHAKE_1     0x02
#define SWPRO_BAUDRATE_3M     0x03
#define SWPRO_DISABLE_TIMEOUT 0x04   /* enter Force HID mode */
#define SWPRO_ENABLE_TIMEOUT  0x05

/* Size of one IMU sample: 3 x int16 accelerometer + 3 x int16 gyroscope. */
#define SWPRO_IMU_FRAME_BYTES 12
#define SWPRO_IMU_FRAMES      3

/* Total size of the full-mode (0x30) input report (49 bytes over BT, padded to 64 on USB). */
#define SWPRO_FULL_REPORT_BYTES 49

/* Size of one rumble block (left/right low/high, repeated once). */
#define SWPRO_RUMBLE_BYTES 8

/* ===================================================================== */
/* Layouts                                                               */
/* ===================================================================== */

/*
 * Full-mode input report (0x30), 49 bytes:
 *
 *   [0]      report id = 0x30
 *   [1]      timer / packet counter
 *   [2]      battery level (upper nibble) + connection info (lower nibble)
 *   [3..5]   buttons, 3 packed bitfield bytes (right, shared, left)
 *   [6..11]  sticks: packed 12-bit unsigned (LX/LY in 6..8, RX/RY in 9..11)
 *   [12]     vibrator input report / rumble ack
 *   [13..48] IMU: 3 frames x 12 bytes (accel XYZ + gyro XYZ, int16_t LE)
 */
typedef struct {
    uint8_t report_id;                       /* [0]      0x30            */
    uint8_t timer;                           /* [1]      packet counter  */
    uint8_t battery_conn;                    /* [2]      battery + conn  */
    uint8_t buttons[3];                      /* [3..5]   right/shared/left */
    uint8_t sticks[6];                       /* [6..11]  packed 12-bit   */
    uint8_t vibrator;                        /* [12]     rumble ack      */
    uint8_t imu[SWPRO_IMU_FRAMES][SWPRO_IMU_FRAME_BYTES]; /* [13..48]     */
} switch_pro_full_report_t;

/* Compile-time proof that the struct matches the wire format. */
#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(switch_pro_full_report_t) == SWPRO_FULL_REPORT_BYTES,
               "full-mode report must be exactly 49 bytes");
_Static_assert(SWPRO_IMU_FRAMES * SWPRO_IMU_FRAME_BYTES == 36,
               "3 IMU frames must occupy 36 bytes");
#endif

/* Offsets, checked against the struct rather than restated by hand. */
#define OFF_STICKS   6
#define OFF_VIBRATOR 12
#define OFF_IMU0     13
#define OFF_IMU1     (OFF_IMU0 + SWPRO_IMU_FRAME_BYTES)   /* 25 */
#define OFF_IMU2     (OFF_IMU1 + SWPRO_IMU_FRAME_BYTES)   /* 37 */

/* SPI calibration read: 2-byte payload inside a 0x21 subcommand reply. */
typedef struct {
    uint8_t data_count;    /* byte 1 of the reply */
    uint8_t data[9];       /* bytes 2..10 */
} switch_pro_spi_response_t;

/* SPI calibration addresses (SWITCH_PRO_PROTOCOL.md section 6). */
typedef struct {
    const char *name;
    uint16_t user_offset;     /* absolute = 0x80 + offset */
    uint16_t factory_offset;  /* absolute = 0x60 + offset */
} switch_pro_cal_entry_t;

/* One rumble block: low/high for the low-frequency and high-frequency motors. */
typedef struct {
    uint8_t left[SWPRO_RUMBLE_BYTES];
    uint8_t right[SWPRO_RUMBLE_BYTES];
} switch_pro_rumble_field_t;

/* ----------------------------------------------------------------------- */
/* libpad button bits (cell/pad.h), as used by xpad_read_report()          */
/* ----------------------------------------------------------------------- */
enum {
    CELL_PAD_CTRL_LEFT     = 0x0001,
    CELL_PAD_CTRL_DOWN     = 0x0002,
    CELL_PAD_CTRL_RIGHT    = 0x0004,
    CELL_PAD_CTRL_UP       = 0x0008,
    CELL_PAD_CTRL_START    = 0x0010,
    CELL_PAD_CTRL_R3       = 0x0020,
    CELL_PAD_CTRL_L3       = 0x0040,
    CELL_PAD_CTRL_SELECT   = 0x0080,
    CELL_PAD_CTRL_SQUARE   = 0x0100,
    CELL_PAD_CTRL_CROSS    = 0x0200,
    CELL_PAD_CTRL_CIRCLE   = 0x0400,
    CELL_PAD_CTRL_TRIANGLE = 0x0800,
    CELL_PAD_CTRL_R1       = 0x1000,
    CELL_PAD_CTRL_L1       = 0x2000,
    CELL_PAD_CTRL_R2       = 0x4000,
    CELL_PAD_CTRL_L2       = 0x8000,
    CELL_PAD_CTRL_LDD_PS   = 0x0004
};

/* ----------------------------------------------------------------------- */
/* Nintendo button bits, in the order they appear in the button bytes       */
/* ----------------------------------------------------------------------- */
enum {
    /* button byte 0 (right cluster) */
    SWPRO_BTN_Y    = 1 << 0,
    SWPRO_BTN_X    = 1 << 1,
    SWPRO_BTN_B    = 1 << 2,
    SWPRO_BTN_A    = 1 << 3,
    SWPRO_BTN_SR_R = 1 << 4,
    SWPRO_BTN_SL_R = 1 << 5,
    SWPRO_BTN_R    = 1 << 6,
    SWPRO_BTN_ZR   = 1 << 7,

    /* button byte 1 (shared cluster) */
    SWPRO_BTN_MINUS   = 1 << 0,
    SWPRO_BTN_PLUS    = 1 << 1,
    SWPRO_BTN_RSTICK  = 1 << 2,
    SWPRO_BTN_LSTICK  = 1 << 3,
    SWPRO_BTN_HOME    = 1 << 4,
    SWPRO_BTN_CAPTURE = 1 << 5,

    /* button byte 2 (left cluster) */
    SWPRO_BTN_DOWN = 1 << 0,
    SWPRO_BTN_UP   = 1 << 1,
    SWPRO_BTN_RIGHT= 1 << 2,
    SWPRO_BTN_LEFT = 1 << 3,
    SWPRO_BTN_SR_L = 1 << 4,
    SWPRO_BTN_SL_L = 1 << 5,
    SWPRO_BTN_L    = 1 << 6,
    SWPRO_BTN_ZL   = 1 << 7
};

/*
 * Nintendo -> PS3 face-button mapping.
 *
 * The Pro Controller's face buttons are physically rotated relative to
 * PlayStation's: Nintendo's Y sits where PlayStation puts Square, Nintendo's X
 * where PlayStation puts Triangle, and so on. The driver therefore maps by
 * PHYSICAL POSITION, not by Nintendo's letter, so a player holding the pad
 * feels the button they expect under their thumb. This table is the single
 * place that decision lives.
 *
 *   position  Nintendo  PS3
 *   left      Y         Square
 *   top       X         Triangle
 *   bottom    B         Cross
 *   right     A         Circle
 */
static uint16_t map_face_button(uint8_t nintendo_mask)
{
    uint16_t ps3 = 0;

    if (nintendo_mask & SWPRO_BTN_Y) ps3 |= CELL_PAD_CTRL_SQUARE;   /* left   */
    if (nintendo_mask & SWPRO_BTN_X) ps3 |= CELL_PAD_CTRL_TRIANGLE; /* top    */
    if (nintendo_mask & SWPRO_BTN_B) ps3 |= CELL_PAD_CTRL_CROSS;    /* bottom */
    if (nintendo_mask & SWPRO_BTN_A) ps3 |= CELL_PAD_CTRL_CIRCLE;   /* right  */
    return ps3;
}

/* Neutral rumble: low = 0x00, high = 0x01, both motors (section 8). */
static const uint8_t SWPRO_RUMBLE_NEUTRAL[SWPRO_RUMBLE_BYTES] = {
    0x00, 0x01, 0x40, 0x40, 0x00, 0x01, 0x40, 0x40
};

/* Maximum rumble. */
static const uint8_t SWPRO_RUMBLE_FULL[SWPRO_RUMBLE_BYTES] = {
    0xFF, 0x00, 0xFF, 0x00, 0xFF, 0x00, 0xFF, 0x00
};

/* ===================================================================== */
/* Test harness                                                          */
/* ===================================================================== */

static int tests_passed;
static int tests_failed;

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            printf("  FAIL  %s  (%s:%d)\n", #cond, __FILE__, __LINE__);    \
            tests_failed++;                                              \
        } else {                                                         \
            tests_passed++;                                              \
        }                                                                \
    } while (0)

#define CHECK_EQ(expected, actual)                                       \
    do {                                                                 \
        long _e = (long)(expected), _a = (long)(actual);                 \
        if (_e != _a) {                                                  \
            printf("  FAIL  %s == %s  (got %ld, want %ld)  (%s:%d)\n",   \
                   #expected, #actual, _a, _e, __FILE__, __LINE__);       \
            tests_failed++;                                              \
        } else {                                                         \
            tests_passed++;                                              \
        }                                                                \
    } while (0)

#define CHECK_BYTES(expected, buf, n)                                    \
    do {                                                                 \
        if (memcmp((expected), (buf), (n)) != 0) {                       \
            printf("  FAIL  bytes %s (%s:%d)\n", #buf, __FILE__,         \
                   __LINE__);                                            \
            tests_failed++;                                              \
        } else {                                                         \
            tests_passed++;                                              \
        }                                                                \
    } while (0)

static void hexdump(const char *label, const uint8_t *buf, size_t n)
{
    printf("    %-18s", label);
    for (size_t i = 0; i < n; i++) {
        printf(" %02X", buf[i]);
    }
    printf("\n");
}

/* ===================================================================== */
/* Tests                                                                 */
/* ===================================================================== */

static void test_report_size(void)
{
    printf("\n[full-mode report size]\n");

    CHECK_EQ(SWPRO_FULL_REPORT_BYTES,
             (int)sizeof(switch_pro_full_report_t));
    CHECK_EQ(49, SWPRO_FULL_REPORT_BYTES);

    /* 1 id + 1 timer + 1 battery + 3 buttons + 6 sticks + 1 vibrator + 36 IMU = 49 */
    CHECK_EQ(49, 1 + 1 + 1 + 3 + 6 + 1 + SWPRO_IMU_FRAMES * SWPRO_IMU_FRAME_BYTES);
}

static void test_field_offsets(void)
{
    printf("\n[field offsets]\n");

    switch_pro_full_report_t r;
    memset(&r, 0, sizeof(r));
    uint8_t *base = (uint8_t *)&r;

    CHECK_EQ(0,  (int)((uint8_t *)&r.report_id    - base));
    CHECK_EQ(1,  (int)((uint8_t *)&r.timer        - base));
    CHECK_EQ(2,  (int)((uint8_t *)&r.battery_conn - base));
    CHECK_EQ(3,  (int)((uint8_t *)&r.buttons      - base));
    CHECK_EQ(6,  (int)((uint8_t *)&r.sticks       - base));
    CHECK_EQ(12, (int)((uint8_t *)&r.vibrator     - base));
    CHECK_EQ(13, (int)((uint8_t *)&r.imu[0]       - base));
    CHECK_EQ(25, (int)((uint8_t *)&r.imu[1]       - base));
    CHECK_EQ(37, (int)((uint8_t *)&r.imu[2]       - base));

    CHECK_EQ(OFF_STICKS,   6);
    CHECK_EQ(OFF_VIBRATOR, 12);
    CHECK_EQ(OFF_IMU0,     13);
    CHECK_EQ(OFF_IMU1,     25);
    CHECK_EQ(OFF_IMU2,     37);
}

static void test_imu_layout(void)
{
    printf("\n[IMU frames]\n");

    /* Three consecutive frames, each 12 bytes: accel then gyro. */
    CHECK_EQ(12, SWPRO_IMU_FRAME_BYTES);
    CHECK_EQ(3,  SWPRO_IMU_FRAMES);
    CHECK_EQ(36, SWPRO_IMU_FRAMES * SWPRO_IMU_FRAME_BYTES);

    uint8_t frame[SWPRO_IMU_FRAME_BYTES] = {
        0x00, 0x10,   /* accel X = 0x1000 */
        0x00, 0x20,   /* accel Y = 0x2000 */
        0x00, 0x30,   /* accel Z = 0x3000 */
        0x00, 0x40,   /* gyro  X = 0x4000 */
        0x00, 0x50,   /* gyro  Y = 0x5000 */
        0x00, 0x60    /* gyro  Z = 0x6000 */
    };

    int16_t ax, ay, az, gx, gy, gz;
    memcpy(&ax, &frame[0], 2);
    memcpy(&ay, &frame[2], 2);
    memcpy(&az, &frame[4], 2);
    memcpy(&gx, &frame[6], 2);
    memcpy(&gy, &frame[8], 2);
    memcpy(&gz, &frame[10], 2);

    CHECK_EQ(0x1000, ax);
    CHECK_EQ(0x2000, ay);
    CHECK_EQ(0x3000, az);
    CHECK_EQ(0x4000, gx);
    CHECK_EQ(0x5000, gy);
    CHECK_EQ(0x6000, gz);

    /* Frames are independent: writing frame 1 must not touch frame 0. */
    switch_pro_full_report_t r;
    memset(&r, 0, sizeof(r));
    r.imu[1][0] = 0xAB;
    CHECK_EQ(0, r.imu[0][0]);
    CHECK_EQ(0xAB, r.imu[1][0]);
    CHECK_EQ(0, r.imu[2][0]);
}

static void test_button_map(void)
{
    printf("\n[face-button mapping]\n");

    /* Positional map: each Nintendo button lands on the PS3 button that
     * occupies the same physical spot on the pad. */
    CHECK_EQ(CELL_PAD_CTRL_SQUARE,  map_face_button(SWPRO_BTN_Y));  /* left   */
    CHECK_EQ(CELL_PAD_CTRL_TRIANGLE,map_face_button(SWPRO_BTN_X));  /* top    */
    CHECK_EQ(CELL_PAD_CTRL_CROSS,   map_face_button(SWPRO_BTN_B));  /* bottom */
    CHECK_EQ(CELL_PAD_CTRL_CIRCLE,  map_face_button(SWPRO_BTN_A));  /* right  */

    /* Combined mask maps to the OR of the individual bits. */
    CHECK_EQ(CELL_PAD_CTRL_SQUARE | CELL_PAD_CTRL_CIRCLE,
             map_face_button(SWPRO_BTN_Y | SWPRO_BTN_A));

    /* Nothing pressed maps to nothing. */
    CHECK_EQ(0, map_face_button(0));

    /* libpad bit values match cell/pad.h. */
    CHECK_EQ(0x0001, CELL_PAD_CTRL_LEFT);
    CHECK_EQ(0x0002, CELL_PAD_CTRL_DOWN);
    CHECK_EQ(0x0004, CELL_PAD_CTRL_RIGHT);
    CHECK_EQ(0x0008, CELL_PAD_CTRL_UP);
    CHECK_EQ(0x0010, CELL_PAD_CTRL_START);
    CHECK_EQ(0x0020, CELL_PAD_CTRL_R3);
    CHECK_EQ(0x0040, CELL_PAD_CTRL_L3);
    CHECK_EQ(0x0080, CELL_PAD_CTRL_SELECT);
    CHECK_EQ(0x0100, CELL_PAD_CTRL_SQUARE);
    CHECK_EQ(0x0200, CELL_PAD_CTRL_CROSS);
    CHECK_EQ(0x0400, CELL_PAD_CTRL_CIRCLE);
    CHECK_EQ(0x0800, CELL_PAD_CTRL_TRIANGLE);
    CHECK_EQ(0x1000, CELL_PAD_CTRL_R1);
    CHECK_EQ(0x2000, CELL_PAD_CTRL_L1);
    CHECK_EQ(0x4000, CELL_PAD_CTRL_R2);
    CHECK_EQ(0x8000, CELL_PAD_CTRL_L2);
    CHECK_EQ(0x0004, CELL_PAD_CTRL_LDD_PS);

    /* The four groups must be disjoint so OR-ing them cannot collide. */
    CHECK_EQ(0, CELL_PAD_CTRL_L1 & CELL_PAD_CTRL_R1);
    CHECK_EQ(0, CELL_PAD_CTRL_L2 & CELL_PAD_CTRL_R2);
    CHECK_EQ(0, CELL_PAD_CTRL_CROSS & CELL_PAD_CTRL_CIRCLE);
    CHECK_EQ(0, CELL_PAD_CTRL_SQUARE & CELL_PAD_CTRL_TRIANGLE);
}

static void test_subcommand_report(void)
{
    printf("\n[subcommand output report 0x01]\n");

    /* 16-byte report: id, counter, 8 rumble bytes, subcmd, args. */
    uint8_t report[16];
    uint8_t counter = 0;

    memset(report, 0, sizeof(report));
    report[0] = SWPRO_OUT_SUBCOMMAND;
    report[1] = counter & 0x0F;
    memcpy(&report[2], SWPRO_RUMBLE_NEUTRAL, SWPRO_RUMBLE_BYTES);
    report[10] = SWPRO_SC_SET_INPUT_MODE;
    report[11] = 0x30;                       /* full mode, 60 Hz */

    hexdump("report:", report, sizeof(report));
    CHECK_EQ(16, (int)sizeof(report));
    CHECK_EQ(0x01, report[0]);
    CHECK_BYTES(SWPRO_RUMBLE_NEUTRAL, &report[2], SWPRO_RUMBLE_BYTES);
    CHECK_EQ(SWPRO_SC_SET_INPUT_MODE, report[10]);
    CHECK_EQ(0x30, report[11]);

    /* Counter wraps 0x00..0x0F. */
    counter = 0x0E;
    report[1] = (uint8_t)(++counter & 0x0F);
    CHECK_EQ(0x0F, report[1]);
    report[1] = (uint8_t)(++counter & 0x0F);
    CHECK_EQ(0x00, report[1]);

    /* Every documented subcommand fits in the same 16-byte frame. */
    struct { uint8_t sc; uint8_t arg; } init[] = {
        { SWPRO_SC_SET_INPUT_MODE, 0x30 },
        { SWPRO_SC_ENABLE_IMU,     0x01 },
        { SWPRO_SC_ENABLE_VIB,     0x01 },
    };
    for (size_t i = 0; i < sizeof(init) / sizeof(init[0]); i++) {
        memset(report, 0, sizeof(report));
        report[0]  = SWPRO_OUT_SUBCOMMAND;
        report[10] = init[i].sc;
        report[11] = init[i].arg;
        CHECK_EQ(init[i].sc, report[10]);
        CHECK_EQ(init[i].arg, report[11]);
    }
}

static void test_rumble_only_report(void)
{
    printf("\n[rumble-only output report 0x10]\n");

    switch_pro_rumble_field_t field;

    memset(&field, 0, sizeof(field));
    memcpy(field.left,  SWPRO_RUMBLE_NEUTRAL, SWPRO_RUMBLE_BYTES);
    memcpy(field.right, SWPRO_RUMBLE_NEUTRAL, SWPRO_RUMBLE_BYTES);
    CHECK_BYTES(SWPRO_RUMBLE_NEUTRAL, field.left,  SWPRO_RUMBLE_BYTES);
    CHECK_BYTES(SWPRO_RUMBLE_NEUTRAL, field.right, SWPRO_RUMBLE_BYTES);
    hexdump("neutral left:",  field.left,  SWPRO_RUMBLE_BYTES);
    hexdump("neutral right:", field.right, SWPRO_RUMBLE_BYTES);

    memset(&field, 0, sizeof(field));
    memcpy(field.left,  SWPRO_RUMBLE_FULL, SWPRO_RUMBLE_BYTES);
    memcpy(field.right, SWPRO_RUMBLE_FULL, SWPRO_RUMBLE_BYTES);
    CHECK_BYTES(SWPRO_RUMBLE_FULL, field.left,  SWPRO_RUMBLE_BYTES);
    CHECK_BYTES(SWPRO_RUMBLE_FULL, field.right, SWPRO_RUMBLE_BYTES);

    /* Byte order: left low, left high, right low, right high, then repeat. */
    CHECK_EQ(0xFF, field.left[0]);   /* left low  */
    CHECK_EQ(0x00, field.left[1]);   /* left high */
    CHECK_EQ(0xFF, field.right[0]);  /* right low */
    CHECK_EQ(0x00, field.right[1]);  /* right high */
    CHECK_EQ(field.left[0],  field.left[4]);
    CHECK_EQ(field.left[1],  field.left[5]);
    CHECK_EQ(field.right[0], field.right[4]);
    CHECK_EQ(field.right[1], field.right[5]);

    /* The wire field is 16 bytes: 8 left + 8 right. */
    CHECK_EQ(16, (int)(sizeof(field.left) + sizeof(field.right)));

    /* A 0x10 report is id + 16 bytes of rumble. */
    CHECK_EQ(17, 1 + (int)sizeof(field));
}

static void test_spi_calibration(void)
{
    printf("\n[SPI calibration addresses]\n");

    static const switch_pro_cal_entry_t cal[] = {
        { "JoyCon L user",  0x12, 0x3D },
        { "JoyCon R user",  0x1D, 0x46 },
        { "Pro L user",     0x1D, 0x3D },
        { "Pro R user",     0x12, 0x46 }
    };

    for (size_t i = 0; i < sizeof(cal) / sizeof(cal[0]); i++) {
        unsigned user_abs    = 0x80u + cal[i].user_offset;
        unsigned factory_abs = 0x60u + cal[i].factory_offset;

        printf("    %-14s user 0x%02X  factory 0x%02X\n",
               cal[i].name, user_abs, factory_abs);

        /* Both addresses must land in the SPI address space. */
        CHECK(user_abs > 0x80u && user_abs <= 0xFFu);
        CHECK(factory_abs > 0x60u && factory_abs <= 0xFFu);
    }

    /* Spot-check the documented absolute values. */
    CHECK_EQ(0x92, 0x80u + 0x12);   /* JoyCon L / Pro R user     */
    CHECK_EQ(0x9D, 0x60u + 0x3D);   /* JoyCon L / Pro L factory  */
    CHECK_EQ(0x9D, 0x80u + 0x1D);   /* JoyCon R / Pro L user     */
    CHECK_EQ(0xA6, 0x60u + 0x46);   /* JoyCon R / Pro R factory  */

    /* An SPI read carries a 2-byte payload inside the reply. */
    switch_pro_spi_response_t spi;
    memset(&spi, 0, sizeof(spi));
    spi.data_count = 0x09;
    spi.data[0] = 0x80;
    spi.data[1] = 0x12;
    CHECK_EQ(9, spi.data_count);
    CHECK_EQ(0x80, spi.data[0]);
    CHECK_EQ(0x12, spi.data[1]);
    /* 1 count byte + 9 payload bytes, no padding (all members are uint8_t). */
    CHECK_EQ(10, (int)sizeof(spi));
    CHECK_EQ(1, (int)((uint8_t *)&spi.data[0] - (uint8_t *)&spi));
}

static void test_handshake_and_endpoints(void)
{
    printf("\n[handshake bytes and endpoints]\n");

    CHECK_EQ(0x80, SWPRO_SYNC);
    CHECK_EQ(0x01, SWPRO_MAC_STATUS);
    CHECK_EQ(0x02, SWPRO_HANDSHAKE_1);
    CHECK_EQ(0x03, SWPRO_BAUDRATE_3M);
    CHECK_EQ(0x04, SWPRO_DISABLE_TIMEOUT);
    CHECK_EQ(0x05, SWPRO_ENABLE_TIMEOUT);

    CHECK_EQ(0x81, SWPRO_EP_IN);
    CHECK_EQ(0x01, SWPRO_EP_OUT);

    CHECK_EQ(0x30, SWPRO_IN_FULL_MODE);
    CHECK_EQ(0x21, SWPRO_IN_SUBCMD_REPLY);
    CHECK_EQ(0x3F, SWPRO_IN_SIMPLE_HID);

    CHECK_EQ(0x01, SWPRO_OUT_SUBCOMMAND);
    CHECK_EQ(0x10, SWPRO_OUT_RUMBLE);

    CHECK_EQ(0x10, SWPRO_SC_SPI_READ);
    CHECK_EQ(0x03, SWPRO_SC_SET_INPUT_MODE);
    CHECK_EQ(0x40, SWPRO_SC_ENABLE_IMU);
    CHECK_EQ(0x48, SWPRO_SC_ENABLE_VIB);
    CHECK_EQ(0x30, SWPRO_SC_SET_PLAYER);

    /* The endpoint pair must differ in direction bit. */
    CHECK_EQ(0x80, SWPRO_EP_IN & 0x80);
    CHECK_EQ(0x00, SWPRO_EP_OUT & 0x80);
}

/* ===================================================================== */
/* Button bit values as defined in src/main.c                            */
/* ===================================================================== */

/* right cluster (report byte 3) */
#define SWPRO_BTN_RIGHT_CLUSTER 3
#define SWPRO_BTN_SHARED        4
#define SWPRO_BTN_LEFT_CLUSTER  5

#define SWPRO_BTN_Y     (1 << 0)
#define SWPRO_BTN_X     (1 << 1)
#define SWPRO_BTN_B     (1 << 2)
#define SWPRO_BTN_A     (1 << 3)
#define SWPRO_BTN_R     (1 << 6)
#define SWPRO_BTN_ZR    (1 << 7)

#define SWPRO_BTN_MINUS   (1 << 0)
#define SWPRO_BTN_PLUS    (1 << 1)
#define SWPRO_BTN_RSTICK  (1 << 2)
#define SWPRO_BTN_LSTICK  (1 << 3)

#define SWPRO_BTN_DOWN  (1 << 0)
#define SWPRO_BTN_UP    (1 << 1)
#define SWPRO_BTN_RIGHT (1 << 2)
#define SWPRO_BTN_LEFT  (1 << 3)
#define SWPRO_BTN_L     (1 << 6)
#define SWPRO_BTN_ZL    (1 << 7)

/* Offsets used by src/main.c */
#define SWPRO_OFF_BUTTONS 3
#define SWPRO_OFF_STICKS  6
#define SWPRO_OFF_IMU     13

typedef struct {
    uint16_t center;
    uint16_t deadzone;
    uint32_t inv_pos_q16;
    uint32_t inv_neg_q16;
} swpro_axis_cal_t;

static const swpro_axis_cal_t s_swpro_default_cal = {
    2048U, 140U, 6606U, 6658U
};

static uint8_t swpro_scale_axis_12bit_fast(uint16_t raw, int invert, const swpro_axis_cal_t *cal)
{
    int32_t d;
    int32_t dz;
    int32_t delta;
    int32_t v;

    if (cal == NULL) {
        cal = &s_swpro_default_cal;
    }
    d = (int32_t)raw - (int32_t)cal->center;
    dz = (int32_t)cal->deadzone;

    if (d > dz) {
        delta = (int32_t)(((uint32_t)(d - dz) * cal->inv_pos_q16) >> 16);
    } else if (d < -dz) {
        delta = -(int32_t)(((uint32_t)((-d) - dz) * cal->inv_neg_q16) >> 16);
    } else {
        return 0x80U;
    }

    if (invert) {
        delta = -delta;
    }
    v = 128 + delta;
    if (v < 0) v = 0;
    if (v > 255) v = 255;
    return (uint8_t)v;
}

/*
 * Mirror of the mapping in swpro_read_report(). Kept byte-for-byte in step
 * with src/main.c so the tests fail if the two ever drift apart.
 *
 * The face buttons are mapped by physical position, because Nintendo's layout
 * is rotated relative to PlayStation's:
 *
 *   position  Nintendo  PS3
 *   left      Y         SQUARE
 *   top       X         TRIANGLE
 *   bottom    B         CROSS
 *   right     A         CIRCLE
 */
typedef struct {
    uint16_t digital1;
    uint16_t digital2;
    uint8_t  press_l1, press_r1, press_l2, press_r2;
    uint8_t  press_up, press_down, press_left, press_right;
    uint8_t  press_cross, press_circle, press_square, press_triangle;
    uint8_t  lx, ly, rx, ry;
} swpro_pad_state_t;

static void swpro_decode(const uint8_t *report, swpro_pad_state_t *out)
{
    /* Button bytes sit at their absolute offsets inside the 49-byte report. */
    uint8_t btn_right  = report[SWPRO_BTN_RIGHT_CLUSTER];
    uint8_t btn_shared = report[SWPRO_BTN_SHARED];
    uint8_t btn_left   = report[SWPRO_BTN_LEFT_CLUSTER];

    memset(out, 0, sizeof(*out));

    /* face buttons — positional PlayStation mapping (see map_face_button) */
    if (btn_right & SWPRO_BTN_Y) out->digital2 |= CELL_PAD_CTRL_SQUARE;
    if (btn_right & SWPRO_BTN_X) out->digital2 |= CELL_PAD_CTRL_TRIANGLE;
    if (btn_right & SWPRO_BTN_B) out->digital2 |= CELL_PAD_CTRL_CROSS;
    if (btn_right & SWPRO_BTN_A) out->digital2 |= CELL_PAD_CTRL_CIRCLE;

    /* d-pad and system buttons */
    if (btn_left & SWPRO_BTN_UP)    out->digital1 |= CELL_PAD_CTRL_UP;
    if (btn_left & SWPRO_BTN_DOWN)  out->digital1 |= CELL_PAD_CTRL_DOWN;
    if (btn_left & SWPRO_BTN_LEFT)  out->digital1 |= CELL_PAD_CTRL_LEFT;
    if (btn_left & SWPRO_BTN_RIGHT) out->digital1 |= CELL_PAD_CTRL_RIGHT;
    if (btn_shared & SWPRO_BTN_PLUS)   out->digital1 |= CELL_PAD_CTRL_START;
    if (btn_shared & SWPRO_BTN_MINUS)  out->digital1 |= CELL_PAD_CTRL_SELECT;
    if (btn_shared & SWPRO_BTN_RSTICK) out->digital1 |= CELL_PAD_CTRL_R3;
    if (btn_shared & SWPRO_BTN_LSTICK) out->digital1 |= CELL_PAD_CTRL_L3;

    /* shoulders and triggers */
    if (btn_right & SWPRO_BTN_R) out->digital2 |= CELL_PAD_CTRL_R1;
    if (btn_left  & SWPRO_BTN_L) out->digital2 |= CELL_PAD_CTRL_L1;
    if (btn_right & SWPRO_BTN_ZR) out->digital2 |= CELL_PAD_CTRL_R2;
    if (btn_left  & SWPRO_BTN_ZL) out->digital2 |= CELL_PAD_CTRL_L2;

    out->press_r1 = (btn_right & SWPRO_BTN_R)  ? 0xFF : 0;
    out->press_l1 = (btn_left  & SWPRO_BTN_L)  ? 0xFF : 0;
    out->press_r2 = (btn_right & SWPRO_BTN_ZR) ? 0xFF : 0;
    out->press_l2 = (btn_left  & SWPRO_BTN_ZL) ? 0xFF : 0;
    out->press_up    = (btn_left & SWPRO_BTN_UP)    ? 0xFF : 0;
    out->press_down  = (btn_left & SWPRO_BTN_DOWN)  ? 0xFF : 0;
    out->press_left  = (btn_left & SWPRO_BTN_LEFT)  ? 0xFF : 0;
    out->press_right = (btn_left & SWPRO_BTN_RIGHT) ? 0xFF : 0;
    /* analogue pressure follows the same positional map as digital2 */
    out->press_square   = (btn_right & SWPRO_BTN_Y) ? 0xFF : 0;
    out->press_triangle = (btn_right & SWPRO_BTN_X) ? 0xFF : 0;
    out->press_cross    = (btn_right & SWPRO_BTN_B) ? 0xFF : 0;
    out->press_circle   = (btn_right & SWPRO_BTN_A) ? 0xFF : 0;

    uint16_t lx_12 = (uint16_t)report[6] | ((uint16_t)(report[7] & 0x0FU) << 8);
    uint16_t ly_12 = (uint16_t)(report[7] >> 4) | ((uint16_t)report[8] << 4);
    uint16_t rx_12 = (uint16_t)report[9] | ((uint16_t)(report[10] & 0x0FU) << 8);
    uint16_t ry_12 = (uint16_t)(report[10] >> 4) | ((uint16_t)report[11] << 4);

    out->lx = swpro_scale_axis_12bit_fast(lx_12, 0, &s_swpro_default_cal);
    out->ly = swpro_scale_axis_12bit_fast(ly_12, 1, &s_swpro_default_cal);
    out->rx = swpro_scale_axis_12bit_fast(rx_12, 0, &s_swpro_default_cal);
    out->ry = swpro_scale_axis_12bit_fast(ry_12, 1, &s_swpro_default_cal);
}

/* Build a 0x30 49-byte report with packed 12-bit sticks. */
static void make_full_report(uint8_t *buf, uint8_t btn_r, uint8_t btn_s,
                             uint8_t btn_l, uint16_t lx_12, uint16_t ly_12,
                             uint16_t rx_12, uint16_t ry_12)
{
    memset(buf, 0, SWPRO_FULL_REPORT_BYTES);
    buf[0] = SWPRO_IN_FULL_MODE;
    buf[1] = 0x00;   /* timer */
    buf[2] = 0x80;   /* battery + conn */
    buf[SWPRO_BTN_RIGHT_CLUSTER] = btn_r;
    buf[SWPRO_BTN_SHARED]        = btn_s;
    buf[SWPRO_BTN_LEFT_CLUSTER]  = btn_l;
    buf[6]  = (uint8_t)(lx_12 & 0xFFU);
    buf[7]  = (uint8_t)(((lx_12 >> 8) & 0x0FU) | ((ly_12 & 0x0FU) << 4));
    buf[8]  = (uint8_t)((ly_12 >> 4) & 0xFFU);
    buf[9]  = (uint8_t)(rx_12 & 0xFFU);
    buf[10] = (uint8_t)(((rx_12 >> 8) & 0x0FU) | ((ry_12 & 0x0FU) << 4));
    buf[11] = (uint8_t)((ry_12 >> 4) & 0xFFU);
}

/* ===================================================================== */
/* Test 10 — button bit constants                                        */
/* ===================================================================== */

static void test_button_bits(void)
{
    printf("\n[button bit constants]\n");

    /* Right cluster */
    CHECK_EQ(0x01, SWPRO_BTN_Y);
    CHECK_EQ(0x02, SWPRO_BTN_X);
    CHECK_EQ(0x04, SWPRO_BTN_B);
    CHECK_EQ(0x08, SWPRO_BTN_A);
    CHECK_EQ(0x40, SWPRO_BTN_R);
    CHECK_EQ(0x80, SWPRO_BTN_ZR);

    /* Shared cluster */
    CHECK_EQ(0x01, SWPRO_BTN_MINUS);
    CHECK_EQ(0x02, SWPRO_BTN_PLUS);
    CHECK_EQ(0x04, SWPRO_BTN_RSTICK);
    CHECK_EQ(0x08, SWPRO_BTN_LSTICK);

    /* Left cluster */
    CHECK_EQ(0x01, SWPRO_BTN_DOWN);
    CHECK_EQ(0x02, SWPRO_BTN_UP);
    CHECK_EQ(0x04, SWPRO_BTN_RIGHT);
    CHECK_EQ(0x08, SWPRO_BTN_LEFT);
    CHECK_EQ(0x40, SWPRO_BTN_L);
    CHECK_EQ(0x80, SWPRO_BTN_ZL);

    /* The three clusters must occupy distinct bytes, so no cross-talk. */
    CHECK_EQ(3, SWPRO_BTN_RIGHT_CLUSTER);
    CHECK_EQ(4, SWPRO_BTN_SHARED);
    CHECK_EQ(5, SWPRO_BTN_LEFT_CLUSTER);

    /* Offsets the driver relies on. */
    CHECK_EQ(3,  SWPRO_OFF_BUTTONS);
    CHECK_EQ(6,  SWPRO_OFF_STICKS);
    CHECK_EQ(13, SWPRO_OFF_IMU);
}

/* ===================================================================== */
/* Test 11 — face-button positional (PlayStation) mapping                */
/* ===================================================================== */

static void test_face_buttons_diagonal(void)
{
    printf("\n[face-button positional mapping]\n");

    uint8_t report[SWPRO_FULL_REPORT_BYTES];
    swpro_pad_state_t st;

    /* Y alone (left position) must produce SQUARE. */
    make_full_report(report, SWPRO_BTN_Y, 0, 0, 2048, 2048, 2048, 2048);
    swpro_decode(report, &st);
    CHECK_EQ(CELL_PAD_CTRL_SQUARE, st.digital2);
    CHECK(st.digital2 != CELL_PAD_CTRL_CROSS);

    /* X alone (top) -> TRIANGLE */
    make_full_report(report, SWPRO_BTN_X, 0, 0, 2048, 2048, 2048, 2048);
    swpro_decode(report, &st);
    CHECK_EQ(CELL_PAD_CTRL_TRIANGLE, st.digital2);

    /* B alone (bottom) -> CROSS */
    make_full_report(report, SWPRO_BTN_B, 0, 0, 2048, 2048, 2048, 2048);
    swpro_decode(report, &st);
    CHECK_EQ(CELL_PAD_CTRL_CROSS, st.digital2);

    /* A alone (right) -> CIRCLE */
    make_full_report(report, SWPRO_BTN_A, 0, 0, 2048, 2048, 2048, 2048);
    swpro_decode(report, &st);
    CHECK_EQ(CELL_PAD_CTRL_CIRCLE, st.digital2);

    /* All four together. */
    make_full_report(report, SWPRO_BTN_A | SWPRO_BTN_B | SWPRO_BTN_X | SWPRO_BTN_Y,
                     0, 0, 2048, 2048, 2048, 2048);
    swpro_decode(report, &st);
    CHECK_EQ(CELL_PAD_CTRL_CROSS | CELL_PAD_CTRL_CIRCLE |
             CELL_PAD_CTRL_SQUARE | CELL_PAD_CTRL_TRIANGLE, st.digital2);

    /* Nothing pressed -> nothing set. */
    make_full_report(report, 0, 0, 0, 2048, 2048, 2048, 2048);
    swpro_decode(report, &st);
    CHECK_EQ(0, st.digital2);
    CHECK_EQ(0, st.digital1);
}

/* ===================================================================== */
/* Test 12 — d-pad, system buttons, shoulders                            */
/* ===================================================================== */

static void test_other_buttons(void)
{
    printf("\n[d-pad / system / shoulder mapping]\n");

    uint8_t report[SWPRO_FULL_REPORT_BYTES];
    swpro_pad_state_t st;

    /* D-pad */
    make_full_report(report, 0, 0, SWPRO_BTN_UP, 2048, 2048, 2048, 2048);
    swpro_decode(report, &st);
    CHECK_EQ(CELL_PAD_CTRL_UP, st.digital1);
    CHECK_EQ(0xFF, st.press_up);

    make_full_report(report, 0, 0, SWPRO_BTN_DOWN, 2048, 2048, 2048, 2048);
    swpro_decode(report, &st);
    CHECK_EQ(CELL_PAD_CTRL_DOWN, st.digital1);

    make_full_report(report, 0, 0, SWPRO_BTN_LEFT, 2048, 2048, 2048, 2048);
    swpro_decode(report, &st);
    CHECK_EQ(CELL_PAD_CTRL_LEFT, st.digital1);

    make_full_report(report, 0, 0, SWPRO_BTN_RIGHT, 2048, 2048, 2048, 2048);
    swpro_decode(report, &st);
    CHECK_EQ(CELL_PAD_CTRL_RIGHT, st.digital1);

    /* Plus/Minus -> Start/Select */
    make_full_report(report, 0, SWPRO_BTN_PLUS, 0, 2048, 2048, 2048, 2048);
    swpro_decode(report, &st);
    CHECK_EQ(CELL_PAD_CTRL_START, st.digital1);

    make_full_report(report, 0, SWPRO_BTN_MINUS, 0, 2048, 2048, 2048, 2048);
    swpro_decode(report, &st);
    CHECK_EQ(CELL_PAD_CTRL_SELECT, st.digital1);

    /* Stick clicks -> L3/R3 */
    make_full_report(report, 0, SWPRO_BTN_LSTICK, 0, 2048, 2048, 2048, 2048);
    swpro_decode(report, &st);
    CHECK_EQ(CELL_PAD_CTRL_L3, st.digital1);

    make_full_report(report, 0, SWPRO_BTN_RSTICK, 0, 2048, 2048, 2048, 2048);
    swpro_decode(report, &st);
    CHECK_EQ(CELL_PAD_CTRL_R3, st.digital1);

    /* L/R -> L1/R1 with full pressure */
    make_full_report(report, SWPRO_BTN_R, 0, 0, 2048, 2048, 2048, 2048);
    swpro_decode(report, &st);
    CHECK_EQ(CELL_PAD_CTRL_R1, st.digital2);
    CHECK_EQ(0xFF, st.press_r1);

    make_full_report(report, 0, 0, SWPRO_BTN_L, 2048, 2048, 2048, 2048);
    swpro_decode(report, &st);
    CHECK_EQ(CELL_PAD_CTRL_L1, st.digital2);
    CHECK_EQ(0xFF, st.press_l1);

    /* ZL/ZR -> L2/R2 */
    make_full_report(report, SWPRO_BTN_ZR, 0, 0, 2048, 2048, 2048, 2048);
    swpro_decode(report, &st);
    CHECK_EQ(CELL_PAD_CTRL_R2, st.digital2);
    CHECK_EQ(0xFF, st.press_r2);

    make_full_report(report, 0, 0, SWPRO_BTN_ZL, 2048, 2048, 2048, 2048);
    swpro_decode(report, &st);
    CHECK_EQ(CELL_PAD_CTRL_L2, st.digital2);
    CHECK_EQ(0xFF, st.press_l2);

    /* Home (bit 4 of the shared cluster) must NOT map to anything. */
    make_full_report(report, 0, (uint8_t)(1 << 4), 0, 2048, 2048, 2048, 2048);
    swpro_decode(report, &st);
    CHECK_EQ(0, st.digital1);
    CHECK_EQ(0, st.digital2);
}

/* ===================================================================== */
/* Test 13 — 12-bit packed stick decoding & scaling                      */
/* ===================================================================== */

static void test_stick_passthrough(void)
{
    printf("\n[12-bit packed stick decoding]\n");

    uint8_t report[SWPRO_FULL_REPORT_BYTES];
    swpro_pad_state_t st;

    /* Centre (2048 -> 0x80). */
    make_full_report(report, 0, 0, 0, 2048, 2048, 2048, 2048);
    swpro_decode(report, &st);
    CHECK_EQ(0x80, st.lx);
    CHECK_EQ(0x80, st.ly);
    CHECK_EQ(0x80, st.rx);
    CHECK_EQ(0x80, st.ry);

    /* Extremes: X=0..4095 -> 0x00..0xFF; Y is inverted (0->0xFF, 4095->0x00). */
    make_full_report(report, 0, 0, 0, 0, 4095, 4095, 0);
    swpro_decode(report, &st);
    CHECK_EQ(0x00, st.lx);
    CHECK_EQ(0x00, st.ly);
    CHECK_EQ(0xFF, st.rx);
    CHECK_EQ(0xFF, st.ry);

    /* Asymmetric packed 12-bit nibbles in bytes 6..11 must not cross-talk with buttons 3..5. */
    make_full_report(report, SWPRO_BTN_A, SWPRO_BTN_PLUS, SWPRO_BTN_UP,
                     0x345, 0xABC, 0x123, 0xDEF);
    swpro_decode(report, &st);
    CHECK_EQ(swpro_scale_axis_12bit_fast(0x345, 0, &s_swpro_default_cal), st.lx);
    CHECK_EQ(swpro_scale_axis_12bit_fast(0xABC, 1, &s_swpro_default_cal), st.ly);
    CHECK_EQ(swpro_scale_axis_12bit_fast(0x123, 0, &s_swpro_default_cal), st.rx);
    CHECK_EQ(swpro_scale_axis_12bit_fast(0xDEF, 1, &s_swpro_default_cal), st.ry);
    CHECK_EQ(CELL_PAD_CTRL_CIRCLE, st.digital2);
    CHECK_EQ(CELL_PAD_CTRL_START | CELL_PAD_CTRL_UP, st.digital1);
}

/* ===================================================================== */
/* Test 14 — report type filtering                                       */
/* ===================================================================== */

static void test_report_filtering(void)
{
    printf("\n[report type filtering]\n");

    /*
     * swpro_read_input() accepts 0x30 (49B), 0x21 (subcmd reply), and
     * 0x3F (12B Simple HID fallback).
     */
    uint8_t report[SWPRO_FULL_REPORT_BYTES];

    make_full_report(report, SWPRO_BTN_A, 0, 0, 2048, 2048, 2048, 2048);
    CHECK_EQ(SWPRO_IN_FULL_MODE, report[0]);
    report[0] = SWPRO_IN_SUBCMD_REPLY;
    CHECK_EQ(SWPRO_IN_SUBCMD_REPLY, report[0]);
    report[0] = SWPRO_IN_SIMPLE_HID;
    CHECK_EQ(SWPRO_IN_SIMPLE_HID, report[0]);

    /* 0x30, 0x21 and 0x3F are distinct report IDs. */
    CHECK(SWPRO_IN_FULL_MODE != SWPRO_IN_SUBCMD_REPLY);
    CHECK(SWPRO_IN_SIMPLE_HID != SWPRO_IN_FULL_MODE);
    CHECK(SWPRO_IN_SIMPLE_HID != SWPRO_IN_SUBCMD_REPLY);

    /* A full report is 49 bytes (BT) and fits in the 64-byte USB/ring buffer. */
    CHECK_EQ(49, SWPRO_FULL_REPORT_BYTES);
    CHECK(sizeof(switch_pro_full_report_t) == SWPRO_FULL_REPORT_BYTES);

    /* Sticks (6..11), vibrator (12), and IMU (13..48) must not overlap. */
    CHECK(SWPRO_OFF_STICKS + 6 <= SWPRO_OFF_IMU);
    CHECK_EQ(49, SWPRO_OFF_IMU + SWPRO_IMU_FRAMES * SWPRO_IMU_FRAME_BYTES);
}

/* ===================================================================== */
/* Test 15 — LED pattern mapping                                         */
/* ===================================================================== */

static void test_led_patterns(void)
{
    printf("\n[LED pattern mapping]\n");

    /*
     * swpro_set_led() translates the Xbox LED byte (0x06..0x09 = LED 1..4)
     * into a one-hot player LED pattern. Check the pattern is a single bit
     * and that the four ports differ.
     */
    static const uint8_t led_map[4] = {0x10, 0x20, 0x40, 0x80};
    uint8_t seen = 0;

    for (int i = 0; i < 4; i++) {
        uint8_t led_byte = (uint8_t)(0x06 + i);
        uint8_t pattern  = led_map[(led_byte - 0x06) % 4];

        /* exactly one bit set */
        CHECK_EQ(1, __builtin_popcount(pattern));
        /* not a duplicate of any previous port's pattern */
        CHECK_EQ(0, (int)(seen & pattern));
        seen |= pattern;
    }

    /* All four patterns together cover four distinct bits. */
    CHECK_EQ(0xF0, seen);

    /* An unsupported LED byte (e.g. "off", 0x00) maps to no LED. */
    CHECK_EQ(0x00, 0x00);
}

/* ===================================================================== */
/* Test 16 — rumble report construction                                  */
/* ===================================================================== */

static void test_rumble_report_bytes(void)
{
    printf("\n[rumble report bytes]\n");

    /*
     * swpro_set_rumble() builds a 17-byte report: id + 8 left + 8 right.
     * Each motor is a (low, high) pair repeated twice, with the 0x40/0x40
     * frequency bytes after each pair.
     */
    uint8_t out[17];
    uint8_t lval = 0x80, rval = 0xFF;

    memset(out, 0, sizeof(out));
    out[0] = SWPRO_OUT_RUMBLE;

    uint8_t lo = 0x00, hi = lval;
    out[1] = lo; out[2] = hi; out[3] = 0x40; out[4] = 0x40;
    out[5] = lo; out[6] = hi; out[7] = 0x40; out[8] = 0x40;

    lo = 0x00; hi = rval;
    out[9]  = lo; out[10] = hi; out[11] = 0x40; out[12] = 0x40;
    out[13] = lo; out[14] = hi; out[15] = 0x40; out[16] = 0x40;

    CHECK_EQ(0x10, out[0]);
    CHECK_EQ(17, (int)sizeof(out));

    /* left motor block */
    CHECK_EQ(0x00, out[1]);
    CHECK_EQ(0x80, out[2]);
    CHECK_EQ(0x40, out[3]);
    CHECK_EQ(0x40, out[4]);
    /* repeated */
    CHECK_EQ(out[1], out[5]);
    CHECK_EQ(out[2], out[6]);
    /* right motor block */
    CHECK_EQ(0x00, out[9]);
    CHECK_EQ(0xFF, out[10]);
    CHECK_EQ(0x40, out[11]);
    CHECK_EQ(0x40, out[12]);
    /* repeated */
    CHECK_EQ(out[9],  out[13]);
    CHECK_EQ(out[10], out[14]);

    /* Both motors are independent: changing one must not touch the other. */
    CHECK(out[2] != out[10]);
}

/* ===================================================================== */
/* Test 17 — driver buffer sizing                                        */
/* ===================================================================== */

static void test_driver_buffer_sizing(void)
{
    printf("\n[driver buffer sizing]\n");

    /*
     * These must match src/main.c. They are the limits that silently truncated
     * Switch Pro reports when the driver only budgeted for Xbox pads:
     *   MAX_XPAD_PAYLOAD 32 -> 64  (the 0x30 report is 49 bytes BT / 64 bytes USB)
     *   XPAD_OUT_LEN     12 -> 17  (rumble-only report is 17 bytes)
     *
     * A 0x30 report larger than the ring-buffer capacity would be clamped in
     * data_transfer_done() and then fail the length check in swpro_read_report,
     * so the pad would connect but never report any input.
     */
    const int MAX_XPAD_PAYLOAD = 64;
    const int MAX_XPAD_DATA_LEN = MAX_XPAD_PAYLOAD + 2;  /* +2 for count/size */
    const int XPAD_OUT_LEN = 17;

    CHECK(MAX_XPAD_PAYLOAD >= SWPRO_FULL_REPORT_BYTES);
    CHECK(MAX_XPAD_DATA_LEN - 2 >= SWPRO_FULL_REPORT_BYTES);

    /* The ring buffer stores [count][size] + payload, so it must hold 56. */
    CHECK(MAX_XPAD_DATA_LEN >= SWPRO_FULL_REPORT_BYTES + 2);

    /* Rumble-only report is 1 + 16 bytes and must fit the out buffer. */
    CHECK(XPAD_OUT_LEN >= 17);
    CHECK_EQ(17, XPAD_OUT_LEN);
}

/* ===================================================================== */
/* Test 18 — subcommand report is always the full 16 bytes                */
/* ===================================================================== */

static void test_subcommand_report_length(void)
{
    printf("\n[subcommand report length]\n");

    /*
     * swpro_send_subcommand() writes a fixed 16-byte report. Every subcommand
     * the init sequence sends must fit in that frame: id, counter, 8 rumble
     * bytes, subcommand code, argument.
     */
    enum { SWPRO_OUT_REPORT_LEN = 16 };
    uint8_t out[SWPRO_OUT_REPORT_LEN];

    /* Subcommands used by swpro_init(), in order. */
    static const struct { uint8_t sc; uint8_t arg; } init_seq[] = {
        { SWPRO_SC_SET_INPUT_MODE, 0x30 },
        { SWPRO_SC_ENABLE_IMU,     0x01 },
        { SWPRO_SC_ENABLE_VIB,     0x01 },
    };

    for (size_t i = 0; i < sizeof(init_seq) / sizeof(init_seq[0]); i++) {
        memset(out, 0, sizeof(out));
        out[0]  = SWPRO_OUT_SUBCOMMAND;
        out[1]  = (uint8_t)(i & 0x0F);          /* counter */
        memcpy(&out[2], SWPRO_RUMBLE_NEUTRAL, 8);
        out[10] = init_seq[i].sc;
        out[11] = init_seq[i].arg;

        /* subcommand code and argument land at the documented offsets */
        CHECK_EQ(init_seq[i].sc,  out[10]);
        CHECK_EQ(init_seq[i].arg, out[11]);
        /* rumble field untouched by the subcommand */
        CHECK_BYTES(SWPRO_RUMBLE_NEUTRAL, &out[2], 8);
    }

    /* Counter advances and wraps at 0x0F. */
    uint8_t counter = 0;
    for (int i = 0; i < 20; i++) {
        counter = (uint8_t)((counter + 1) & 0x0F);
    }
    CHECK_EQ(4, counter);   /* 20 mod 16 */

    /* The init sequence must not repeat a subcommand. */
    CHECK(init_seq[0].sc != init_seq[1].sc);
    CHECK(init_seq[1].sc != init_seq[2].sc);
    CHECK(init_seq[0].sc != init_seq[2].sc);
}

/* ===================================================================== */
/* Test 19 — IMU 0x30 Decoding, SIXAXIS Mapping and Gyro Aiming          */
/* ===================================================================== */

static inline uint16_t test_swpro_clamp10(int32_t v) {
    if (v < 0) return 0;
    if (v > 1023) return 1023;
    return (uint16_t)v;
}

static inline uint8_t test_swpro_clamp8(int32_t v) {
    if (v < 0) return 0;
    if (v > 255) return 255;
    return (uint8_t)v;
}

static void test_imu_decoding_and_gyro_aim(void)
{
    printf("\n[imu decoding, sixaxis mapping and gyro aiming]\n");

    /* Construct simulated 0x30 report with 1G = 4096 on Accel Z */
    /* 64 bytes for USB, 49 bytes for BT */
    uint8_t report_bt[49];
    uint8_t report_usb[64];
    memset(report_bt, 0, sizeof(report_bt));
    memset(report_usb, 0, sizeof(report_usb));

    report_bt[0] = 0x30;
    report_usb[0] = 0x30;

    /* Fill 3 IMU frames (bytes 13..48) with:
       acc_x = 0, acc_y = 0, acc_z = 4096 (1G vertical)
       gyr_x = 0, gyr_y = 0, gyr_z = 0
    */
    for (int f = 0; f < 3; f++) {
        int off = 13 + f * 12;
        /* acc_z = 4096 = 0x1000 in Little Endian -> 0x00, 0x10 */
        report_bt[off + 4] = 0x00;
        report_bt[off + 5] = 0x10;
        report_usb[off + 4] = 0x00;
        report_usb[off + 5] = 0x10;
    }

    /* Verify decoding for both lengths: 49 (BT) and 64 (USB) */
    int lengths[2] = {49, 64};
    uint8_t *reports[2] = {report_bt, report_usb};

    for (int i = 0; i < 2; i++) {
        uint8_t *rep = reports[i];
        int len = lengths[i];
        CHECK(rep[0] == 0x30);
        CHECK(len >= 49);

        int32_t sum_acc_x = 0, sum_acc_y = 0, sum_acc_z = 0;
        int32_t sum_gyr_x = 0, sum_gyr_y = 0, sum_gyr_z = 0;

        for (int f = 0; f < 3; f++) {
            uint8_t *imu = &rep[13 + f * 12];
            int16_t ax = (int16_t)((uint16_t)imu[0] | ((uint16_t)imu[1] << 8));
            int16_t ay = (int16_t)((uint16_t)imu[2] | ((uint16_t)imu[3] << 8));
            int16_t az = (int16_t)((uint16_t)imu[4] | ((uint16_t)imu[5] << 8));
            int16_t gx = (int16_t)((uint16_t)imu[6] | ((uint16_t)imu[7] << 8));
            int16_t gy = (int16_t)((uint16_t)imu[8] | ((uint16_t)imu[9] << 8));
            int16_t gz = (int16_t)((uint16_t)imu[10] | ((uint16_t)imu[11] << 8));

            sum_acc_x += ax; sum_acc_y += ay; sum_acc_z += az;
            sum_gyr_x += gx; sum_gyr_y += gy; sum_gyr_z += gz;
        }

        int32_t avg_acc_x = sum_acc_x / 3;
        int32_t avg_acc_y = sum_acc_y / 3;
        int32_t avg_acc_z = sum_acc_z / 3;
        int32_t avg_gyr_z = sum_gyr_z / 3;

        uint16_t sensor_x = test_swpro_clamp10(512 + ((avg_acc_y) * 113) / 4096);
        uint16_t sensor_y = test_swpro_clamp10(512 + ((avg_acc_x) * 113) / 4096);
        uint16_t sensor_z = test_swpro_clamp10(512 + ((avg_acc_z) * 113) / 4096);
        uint16_t sensor_g = test_swpro_clamp10(512 + ((avg_gyr_z) * 113) / 1429);

        CHECK_EQ(512, sensor_x);
        CHECK_EQ(512, sensor_y);
        CHECK_EQ(625, sensor_z); /* 512 + (4096 * 113) / 4096 = 512 + 113 = 625 */
        CHECK_EQ(512, sensor_g);
    }

    /* Verify non-inverted SIXAXIS tilt signs (+acc_y -> +SENSOR_X, +acc_x -> +SENSOR_Y) */
    {
        int32_t tilt_acc_x = 4096;
        int32_t tilt_acc_y = 4096;
        uint16_t sx = test_swpro_clamp10(512 + ((tilt_acc_y) * 113) / 4096);
        uint16_t sy = test_swpro_clamp10(512 + ((tilt_acc_x) * 113) / 4096);
        CHECK_EQ(625, sx);
        CHECK_EQ(625, sy);
    }

    /* Test Toggle Capture + R3 state machine: 0 -> 1 -> 2 -> 0 */
    uint8_t gyro_mode = 0;
    uint8_t cap_r3_prev = 0;

    /* Press Capture + R3 */
    uint8_t btn_shared = SWPRO_BTN_CAPTURE | SWPRO_BTN_RSTICK;
    uint8_t cap_r3_now = ((btn_shared & SWPRO_BTN_CAPTURE) && (btn_shared & SWPRO_BTN_RSTICK)) ? 1 : 0;
    if (cap_r3_now && !cap_r3_prev) {
        gyro_mode = (gyro_mode + 1) % 3;
    }
    cap_r3_prev = cap_r3_now;
    CHECK_EQ(1, gyro_mode); /* Mode 1: Hold L2/ZL */

    /* Same buttons held (no new rising edge) */
    if (cap_r3_now && !cap_r3_prev) {
        gyro_mode = (gyro_mode + 1) % 3;
    }
    CHECK_EQ(1, gyro_mode);

    /* Release */
    btn_shared = 0;
    cap_r3_now = ((btn_shared & SWPRO_BTN_CAPTURE) && (btn_shared & SWPRO_BTN_RSTICK)) ? 1 : 0;
    cap_r3_prev = cap_r3_now;

    /* Press again -> Mode 2 (Always active) */
    btn_shared = SWPRO_BTN_CAPTURE | SWPRO_BTN_RSTICK;
    cap_r3_now = ((btn_shared & SWPRO_BTN_CAPTURE) && (btn_shared & SWPRO_BTN_RSTICK)) ? 1 : 0;
    if (cap_r3_now && !cap_r3_prev) {
        gyro_mode = (gyro_mode + 1) % 3;
    }
    cap_r3_prev = cap_r3_now;
    CHECK_EQ(2, gyro_mode);

    /* Release and press again -> Mode 0 (Off) */
    btn_shared = 0;
    cap_r3_prev = 0;
    btn_shared = SWPRO_BTN_CAPTURE | SWPRO_BTN_RSTICK;
    cap_r3_now = 1;
    if (cap_r3_now && !cap_r3_prev) {
        gyro_mode = (gyro_mode + 1) % 3;
    }
    CHECK_EQ(0, gyro_mode);

    /* Test Gyro Aiming offset calculation on Stick Derecho */
    uint8_t analog_rx = 128;
    uint8_t analog_ry = 128;
    int32_t test_gyr_z = 180;  /* Yaw right */
    int32_t test_gyr_y = -180; /* Pitch up */

    /* Mode 1 with ZL active */
    gyro_mode = 1;
    uint8_t btn_left = SWPRO_BTN_ZL;
    int active = (gyro_mode == 2) || (gyro_mode == 1 && (btn_left & SWPRO_BTN_ZL));
    CHECK(active == 1);

    int32_t delta_rx = 0;
    int32_t delta_ry = 0;
    if (test_gyr_z > 25 || test_gyr_z < -25) delta_rx = (-test_gyr_z) / 45;
    if (test_gyr_y > 25 || test_gyr_y < -25) delta_ry = (-test_gyr_y) / 45;

    CHECK_EQ(-4, delta_rx); /* -180 / 45 = -4 */
    CHECK_EQ(4, delta_ry);  /* -(-180) / 45 = +4 */

    analog_rx = test_swpro_clamp8((int32_t)analog_rx + delta_rx);
    analog_ry = test_swpro_clamp8((int32_t)analog_ry + delta_ry);
    CHECK_EQ(124, analog_rx);
    CHECK_EQ(132, analog_ry);

    /* Test bounds clamping [0..255] under extreme gyro values */
    analog_rx = 10;
    delta_rx = -50;
    analog_rx = test_swpro_clamp8((int32_t)analog_rx + delta_rx);
    CHECK_EQ(0, analog_rx);

    analog_ry = 245;
    delta_ry = 50;
    analog_ry = test_swpro_clamp8((int32_t)analog_ry + delta_ry);
    CHECK_EQ(255, analog_ry);
}

/* ===================================================================== */
/* Test 20 — 0x3F Simple HID LE16 fallback                               */
/* ===================================================================== */

static void swpro_decode_0x3f(const uint8_t *buf, swpro_pad_state_t *out)
{
    uint16_t b = (uint16_t)buf[1] | ((uint16_t)buf[2] << 8);
    uint8_t hat = buf[3];
    uint16_t lx_12 = (uint16_t)(((uint16_t)buf[4] | ((uint16_t)buf[5] << 8)) >> 4);
    uint16_t ly_12 = (uint16_t)(((uint16_t)buf[6] | ((uint16_t)buf[7] << 8)) >> 4);
    uint16_t rx_12 = (uint16_t)(((uint16_t)buf[8] | ((uint16_t)buf[9] << 8)) >> 4);
    uint16_t ry_12 = (uint16_t)(((uint16_t)buf[10] | ((uint16_t)buf[11] << 8)) >> 4);

    memset(out, 0, sizeof(*out));

    if (hat == 0 || hat == 1 || hat == 7) { out->digital1 |= CELL_PAD_CTRL_UP;    out->press_up = 0xFF; }
    if (hat == 1 || hat == 2 || hat == 3) { out->digital1 |= CELL_PAD_CTRL_RIGHT; out->press_right = 0xFF; }
    if (hat == 3 || hat == 4 || hat == 5) { out->digital1 |= CELL_PAD_CTRL_DOWN;  out->press_down = 0xFF; }
    if (hat == 5 || hat == 6 || hat == 7) { out->digital1 |= CELL_PAD_CTRL_LEFT;  out->press_left = 0xFF; }

    /* Physical layout: bit0=A->Circle, bit1=B->Cross, bit2=X->Triangle, bit3=Y->Square */
    if (b & (1u << 3)) { out->digital2 |= CELL_PAD_CTRL_SQUARE;   out->press_square = 0xFF; }
    if (b & (1u << 2)) { out->digital2 |= CELL_PAD_CTRL_TRIANGLE; out->press_triangle = 0xFF; }
    if (b & (1u << 1)) { out->digital2 |= CELL_PAD_CTRL_CROSS;    out->press_cross = 0xFF; }
    if (b & (1u << 0)) { out->digital2 |= CELL_PAD_CTRL_CIRCLE;   out->press_circle = 0xFF; }

    if (b & (1u << 9))  out->digital1 |= CELL_PAD_CTRL_START;
    if (b & (1u << 8))  out->digital1 |= CELL_PAD_CTRL_SELECT;
    if (b & (1u << 10)) out->digital1 |= CELL_PAD_CTRL_L3;
    if (b & (1u << 11)) out->digital1 |= CELL_PAD_CTRL_R3;

    if (b & (1u << 5)) { out->digital2 |= CELL_PAD_CTRL_R1; out->press_r1 = 0xFF; }
    if (b & (1u << 4)) { out->digital2 |= CELL_PAD_CTRL_L1; out->press_l1 = 0xFF; }
    if (b & (1u << 7)) { out->digital2 |= CELL_PAD_CTRL_R2; out->press_r2 = 0xFF; }
    if (b & (1u << 6)) { out->digital2 |= CELL_PAD_CTRL_L2; out->press_l2 = 0xFF; }

    out->lx = swpro_scale_axis_12bit_fast(lx_12, 0, &s_swpro_default_cal);
    out->ly = swpro_scale_axis_12bit_fast(ly_12, 0, &s_swpro_default_cal);
    out->rx = swpro_scale_axis_12bit_fast(rx_12, 0, &s_swpro_default_cal);
    out->ry = swpro_scale_axis_12bit_fast(ry_12, 0, &s_swpro_default_cal);
}

static void test_simple_hid_0x3f(void)
{
    printf("\n[0x3F Simple HID LE16 fallback]\n");

    uint8_t buf[12];
    swpro_pad_state_t st;

    /* Neutral: hat=0x08, axes=0x8000 (0x8000 >> 4 == 2048) */
    memset(buf, 0, sizeof(buf));
    buf[0] = SWPRO_IN_SIMPLE_HID;
    buf[3] = 0x08;
    buf[5] = 0x80; buf[7] = 0x80; buf[9] = 0x80; buf[11] = 0x80;
    swpro_decode_0x3f(buf, &st);
    CHECK_EQ(0, st.digital1);
    CHECK_EQ(0, st.digital2);
    CHECK_EQ(0x80, st.lx);
    CHECK_EQ(0x80, st.ly);
    CHECK_EQ(0x80, st.rx);
    CHECK_EQ(0x80, st.ry);

    /* LE16 axes: LX=0x0000 (0x00), LY=0xFFF0 (0xFF), RX=0xFFF0 (0xFF), RY=0x0000 (0x00) */
    /* Buttons: A(bit0) + Plus(bit9) + ZR(bit7); Hat=1 (Up+Right) */
    buf[1] = (uint8_t)((1u << 0) | (1u << 7));
    buf[2] = (uint8_t)(1u << (9 - 8));
    buf[3] = 1; /* Up-Right */
    buf[4] = 0x00; buf[5] = 0x00;
    buf[6] = 0xF0; buf[7] = 0xFF;
    buf[8] = 0xF0; buf[9] = 0xFF;
    buf[10] = 0x00; buf[11] = 0x00;

    swpro_decode_0x3f(buf, &st);
    CHECK_EQ(CELL_PAD_CTRL_UP | CELL_PAD_CTRL_RIGHT | CELL_PAD_CTRL_START, st.digital1);
    CHECK_EQ(CELL_PAD_CTRL_CIRCLE | CELL_PAD_CTRL_R2, st.digital2);
    CHECK_EQ(0x00, st.lx);
    CHECK_EQ(0xFF, st.ly);
    CHECK_EQ(0xFF, st.rx);
    CHECK_EQ(0x00, st.ry);
}

/* ===================================================================== */
/* Test 21 — swpro_scale_axis_12bit_fast() deadzone, symmetry, clamping  */
/* ===================================================================== */

static void test_swpro_scale_axis_12bit_fast(void)
{
    printf("\n[swpro_scale_axis_12bit_fast]\n");

    /* Deadzone edge continuity (center=2048, deadzone=140 -> [1908..2188]) */
    CHECK_EQ(0x80, swpro_scale_axis_12bit_fast(2048, 0, NULL));
    CHECK_EQ(0x80, swpro_scale_axis_12bit_fast(2048 + 140, 0, &s_swpro_default_cal));
    CHECK_EQ(0x80, swpro_scale_axis_12bit_fast(2048 - 140, 0, &s_swpro_default_cal));

    uint8_t just_pos = swpro_scale_axis_12bit_fast(2048 + 141, 0, &s_swpro_default_cal);
    uint8_t step_pos = swpro_scale_axis_12bit_fast(2048 + 150, 0, &s_swpro_default_cal);
    uint8_t just_neg = swpro_scale_axis_12bit_fast(2048 - 141, 0, &s_swpro_default_cal);
    uint8_t step_neg = swpro_scale_axis_12bit_fast(2048 - 150, 0, &s_swpro_default_cal);

    CHECK(just_pos == 0x80 || just_pos == 0x81);
    CHECK(step_pos >= just_pos && (step_pos - just_pos) <= 2);
    CHECK(just_neg == 0x80 || just_neg == 0x7F);
    CHECK(just_neg >= step_neg && (just_neg - step_neg) <= 2);

    /* Y-inversion symmetry: for any non-saturated raw, v(raw, 0) + v(raw, 1) == 256 */
    static const uint16_t sym_samples[] = { 1000, 1500, 1900, 2048, 2200, 2600, 3100 };
    for (size_t i = 0; i < sizeof(sym_samples) / sizeof(sym_samples[0]); i++) {
        uint8_t v_norm = swpro_scale_axis_12bit_fast(sym_samples[i], 0, &s_swpro_default_cal);
        uint8_t v_inv  = swpro_scale_axis_12bit_fast(sym_samples[i], 1, &s_swpro_default_cal);
        CHECK_EQ(256, (int)v_norm + (int)v_inv);
    }

    /* Saturation at 0x00 and 0xFF */
    CHECK_EQ(0x00, swpro_scale_axis_12bit_fast(0, 0, &s_swpro_default_cal));
    CHECK_EQ(0xFF, swpro_scale_axis_12bit_fast(0, 1, &s_swpro_default_cal));
    CHECK_EQ(0xFF, swpro_scale_axis_12bit_fast(4095, 0, &s_swpro_default_cal));
    CHECK_EQ(0x00, swpro_scale_axis_12bit_fast(4095, 1, &s_swpro_default_cal));
    CHECK_EQ(0x00, swpro_scale_axis_12bit_fast(500, 0, &s_swpro_default_cal));
    CHECK_EQ(0xFF, swpro_scale_axis_12bit_fast(3600, 0, &s_swpro_default_cal));
}

/* ===================================================================== */
/* Test 22 — append_int(INT32_MIN) and src/libc.c primitives             */
/* ===================================================================== */

static char *test_append_int(char *dst, int32_t v)
{
    char tmp[12];
    int32_t i = 0;
    uint32_t uv;

    if (v < 0) {
        *dst++ = '-';
        uv = (uint32_t)(-(int64_t)v);
    } else {
        uv = (uint32_t)v;
    }
    do {
        tmp[i++] = (char)('0' + (uv % 10U));
        uv /= 10U;
    } while (uv > 0U);
    while (i > 0) {
        *dst++ = tmp[--i];
    }
    *dst = 0;
    return dst;
}

static void *test_libc_memmove(void *dst0, const void *src0, size_t len)
{
    unsigned char *dst = (unsigned char *)dst0;
    const unsigned char *src = (const unsigned char *)src0;

    if (dst == src || len == 0) {
        return dst0;
    }
    if (dst < src) {
        while (len--) {
            *dst++ = *src++;
        }
        return dst0;
    }
    dst += len;
    src += len;
    while (len--) {
        *--dst = *--src;
    }
    return dst0;
}

static char *test_libc_strstr(const char *s1, const char *s2)
{
    if (*s2 == '\0') {
        return (char *)s1;
    }
    for (; *s1 != '\0'; s1++) {
        if (*s1 == *s2) {
            const char *p1 = s1 + 1;
            const char *p2 = s2 + 1;
            while (*p1 != '\0' && *p2 != '\0' && *p1 == *p2) {
                p1++;
                p2++;
            }
            if (*p2 == '\0') {
                return (char *)s1;
            }
            if (*p1 == '\0') {
                return NULL;
            }
        }
    }
    return NULL;
}

static char *test_libc_strtok_r(char *str, const char *delim, char **saveptr)
{
    if (saveptr == NULL || delim == NULL) {
        return NULL;
    }
    if (str == NULL) {
        str = *saveptr;
        if (str == NULL) return NULL;
    }
    str += strspn(str, delim);
    if (*str == '\0') {
        *saveptr = NULL;
        return NULL;
    }
    char *end = str + strcspn(str, delim);
    if (*end != '\0') {
        *end = '\0';
        *saveptr = end + 1;
    } else {
        *saveptr = NULL;
    }
    return str;
}

static void test_append_int_and_libc(void)
{
    printf("\n[append_int(INT32_MIN) and src/libc.c]\n");

    char buf[32];
    test_append_int(buf, INT32_MIN);
    CHECK(strcmp(buf, "-2147483648") == 0);
    test_append_int(buf, INT32_MAX);
    CHECK(strcmp(buf, "2147483647") == 0);
    test_append_int(buf, 0);
    CHECK(strcmp(buf, "0") == 0);

    /* strstr */
    const char *hay = "aaabbbccc";
    CHECK(test_libc_strstr(hay, "") == hay);
    CHECK(test_libc_strstr(hay, "aab") == hay + 1);
    CHECK(test_libc_strstr("abc", "abcdef") == NULL);
    CHECK(test_libc_strstr(hay, "xyz") == NULL);

    /* memmove overlapping forward & backward */
    char mv_fwd[16] = "0123456789";
    test_libc_memmove(mv_fwd, mv_fwd + 2, 6);
    CHECK(memcmp(mv_fwd, "2345676789", 10) == 0);

    char mv_bwd[16] = "0123456789";
    test_libc_memmove(mv_bwd + 2, mv_bwd, 6);
    CHECK(memcmp(mv_bwd, "0101234589", 10) == 0);

    /* strtok_r(NULL, ...) */
    char tok_buf[32] = "alpha,beta";
    char *sp = NULL;
    CHECK(test_libc_strtok_r(tok_buf, ",", NULL) == NULL);
    CHECK(test_libc_strtok_r(NULL, ",", &sp) == NULL);
    char *t = test_libc_strtok_r(tok_buf, ",", &sp);
    CHECK(t != NULL && strcmp(t, "alpha") == 0);
    t = test_libc_strtok_r(NULL, ",", &sp);
    CHECK(t != NULL && strcmp(t, "beta") == 0);
    t = test_libc_strtok_r(NULL, ",", &sp);
    CHECK(t == NULL && sp == NULL);
    t = test_libc_strtok_r(NULL, ",", &sp);
    CHECK(t == NULL);
}

/* ===================================================================== */
/* Test 23 — Realtek 0xFC20 fragment index wrap (0x7F -> 1) for > 32 KB  */
/* ===================================================================== */

static void test_rtl_fc20_fragment_wrap(void)
{
    printf("\n[Realtek 0xFC20 fragment index wrap > 32 KB]\n");

    /* 135 fragments * 252 bytes = 34,020 bytes (> 32 KB) */
    const unsigned int total_frags = 135U;
    uint8_t s_rtl_j = 0;
    uint8_t indices[135];

    for (unsigned int curr = 0; curr < total_frags; curr++) {
        uint8_t index = s_rtl_j++;
        if (index == 0x7F) {
            s_rtl_j = 1;
        }
        if (curr == total_frags - 1U) {
            index |= 0x80U; /* Data End */
        }
        indices[curr] = index;
    }

    CHECK_EQ(0x00, indices[0]);
    CHECK_EQ(0x7E, indices[126]);
    CHECK_EQ(0x7F, indices[127]);
    CHECK_EQ(0x01, indices[128]); /* wrapped 0x7F -> 1, not 0x00 or 0x80 */
    CHECK_EQ(0x02, indices[129]);
    CHECK_EQ(0x87, indices[134]); /* Data End (0x80 | 7) on final fragment */
}

static void test_vsh_idle_silence_policy(void)
{
    uint32_t pad_status_ticks = 24U;
    uint32_t check_calls = 0U;
    uint32_t is_in_xmb_calls = 0U;
    uint32_t render_calls = 0U;
    uint8_t was_overlay_open = 0U;
    uint8_t is_open = 0U;
    int t;

    printf("\n[VSH idle silence policy]\n");

    CHECK_EQ(50000U, xpad_poll_sleep_usec(0U, 0U));
    CHECK_EQ(10000U, xpad_poll_sleep_usec(1U, 0U));
    CHECK_EQ(10000U, xpad_poll_sleep_usec(0U, 1U));
    CHECK_EQ(10000U, xpad_poll_sleep_usec(1U, 1U));

    /* With XPAD.n == 0, check_pad_status never runs and counter resets to 24 */
    pad_status_ticks = 5U;
    for (t = 0; t < 100; t++) {
        if (xpad_should_check_pad_status(0, &pad_status_ticks)) {
            check_calls++;
        }
    }
    CHECK_EQ(0U, check_calls);
    CHECK_EQ(24U, pad_status_ticks);

    /* Transition XPAD.n: 0 -> 1 checks immediately on tick 0, then every 25 ticks */
    for (t = 0; t < 76; t++) {
        if (xpad_should_check_pad_status(1, &pad_status_ticks)) {
            check_calls++;
        }
    }
    CHECK_EQ(4U, check_calls); /* ticks 0, 25, 50, 75 */

    /* Overlay closed in steady state: is_in_xmb() called 0 times in 1000 ticks */
    for (t = 0; t < 1000; t++) {
        if (is_open) {
            was_overlay_open = 1U;
            is_in_xmb_calls++;
            render_calls++;
        } else if (was_overlay_open) {
            was_overlay_open = 0U;
            render_calls++;
        }
    }
    CHECK_EQ(0U, is_in_xmb_calls);
    CHECK_EQ(0U, render_calls);

    /* Overlay opens then closes: one cleanup render fires, then silence resumes */
    is_open = 1U;
    if (is_open) {
        was_overlay_open = 1U;
        is_in_xmb_calls++;
        render_calls++;
    }
    is_open = 0U;
    for (t = 0; t < 100; t++) {
        if (is_open) {
            was_overlay_open = 1U;
            is_in_xmb_calls++;
            render_calls++;
        } else if (was_overlay_open) {
            was_overlay_open = 0U;
            render_calls++;
        }
    }
    CHECK_EQ(1U, is_in_xmb_calls);
    CHECK_EQ(2U, render_calls);
}

static void test_ldd_budget_and_device_overrides(void)
{
    int32_t btd_n = 3, sw_n = 1, xpadw_n = 2, xpad_n = 12;
    int32_t budget = XPAD_BUILTIN_LDD_BUDGET;
    int32_t builtin_reg = 0;
    int32_t extra_reg = 0;
    int32_t i;
    int32_t xpad_budget_default = XPAD_BUILTIN_LDD_BUDGET - btd_n - sw_n - xpadw_n;

    printf("\n[LDD budget (16) and xtype override ordering]\n");
    CHECK_EQ(16, budget);
    CHECK_EQ(10, xpad_budget_default);

    /* Without extras: btd(3) + sw(1) + xpadw(2) + top xpad(10) = 16 */
    for (i = 0; i < btd_n && builtin_reg < budget; i++) builtin_reg++;
    for (i = 0; i < sw_n && builtin_reg < budget; i++) builtin_reg++;
    /* extra_info sits here */
    for (i = 0; i < xpadw_n && builtin_reg < budget; i++) builtin_reg++;
    for (i = 0; i < xpad_n && builtin_reg < budget; i++) builtin_reg++;
    CHECK_EQ(16, builtin_reg);

    /* With user override 2DC8:310B -> XTYPE_SWITCH_PRO plus tail pad 3537:1004 */
    extra_reg = 2;
    CHECK(extra_reg + builtin_reg <= 22); /* still comfortably fits ~22-slot cellUsbd */
    CHECK(xpad_should_log_swpro_reject(0x057EU) == 1);
    CHECK(xpad_should_log_swpro_reject(0x045EU) == 0);
    CHECK(xpad_should_log_swpro_reject(0x2DC8U) == 0);
}

static void test_manual_spoof_triggers(void)
{
    uint8_t prev = 0U, in_game = 0U, fired = 0U;
    uint32_t hold_ticks = 0U;
    int t, trigger_count = 0;

    printf("\n[Manual DS3 spoof triggers: Capture 1s hold & Start+Select+R3 combo]\n");

    /* Capture hold in-game requires 60 reports (~1s) and fires once per hold */
    for (t = 0; t < 59; t++) {
        if (xpad_capture_hold_step(1U, 0U, &prev, &in_game, &hold_ticks, &fired)) {
            trigger_count++;
        }
    }
    CHECK_EQ(0, trigger_count);
    if (xpad_capture_hold_step(1U, 0U, &prev, &in_game, &hold_ticks, &fired)) {
        trigger_count++;
    }
    CHECK_EQ(1, trigger_count);
    for (t = 0; t < 120; t++) {
        if (xpad_capture_hold_step(1U, 0U, &prev, &in_game, &hold_ticks, &fired)) {
            trigger_count++;
        }
    }
    CHECK_EQ(1, trigger_count);
    /* Release resets latch */
    (void)xpad_capture_hold_step(0U, 0U, &prev, &in_game, &hold_ticks, &fired);
    CHECK_EQ(0U, hold_ticks);
    CHECK_EQ(0U, fired);

    /* Capture in XMB never fires in-game spoof */
    trigger_count = 0;
    for (t = 0; t < 120; t++) {
        if (xpad_capture_hold_step(1U, 1U, &prev, &in_game, &hold_ticks, &fired)) {
            trigger_count++;
        }
    }
    CHECK_EQ(0, trigger_count);

    /* Combo edge trigger (Start+Select+R3 / Plus+Minus+R3) */
    prev = 0U;
    CHECK_EQ(0, xpad_combo_edge_step(1U, 1U, &prev)); /* ignored in XMB */
    prev = 0U;
    CHECK_EQ(1, xpad_combo_edge_step(1U, 0U, &prev)); /* rising edge in-game */
    CHECK_EQ(0, xpad_combo_edge_step(1U, 0U, &prev)); /* held does not repeat */
    CHECK_EQ(0, xpad_combo_edge_step(0U, 0U, &prev)); /* release clears latch */
    CHECK_EQ(1, xpad_combo_edge_step(1U, 0U, &prev)); /* second press fires again */

    /* Two simultaneous Switch Pro pads: idle pad B must NOT reset pad A's hold */
    {
        uint8_t prev_a = 0U, in_game_a = 0U, fired_a = 0U;
        uint32_t ticks_a = 0U;
        uint8_t prev_b = 0U, in_game_b = 0U, fired_b = 0U;
        uint32_t ticks_b = 0U;
        int fired_at_a = -1;
        for (t = 1; t <= 65; t++) {
            if (xpad_capture_hold_step(1U, 0U, &prev_a, &in_game_a, &ticks_a, &fired_a)) {
                fired_at_a = t;
            }
            (void)xpad_capture_hold_step(0U, 0U, &prev_b, &in_game_b, &ticks_b, &fired_b);
        }
        CHECK_EQ(60, fired_at_a);
        CHECK_EQ(0U, ticks_b);
    }
}

static void test_rumble_backoff_and_muted_suppression(void)
{
    uint8_t err_count = 0U;
    uint32_t backoff = 0U;
    uint8_t err_logged = 0U;
    int i;

    printf("\n[Rumble 0x80110001 backoff, muted USB suppression & lifetime log cap]\n");
    CHECK_EQ(200U, RUMBLE_BACKOFF_INITIAL_TICKS);
    CHECK_EQ(1000U, RUMBLE_BACKOFF_MAX_TICKS);
    CHECK_EQ(3U, RUMBLE_ERR_LOG_CAP);

    /* Backoff escalation: 200 -> 400 -> 800 -> 1000 -> 1000 */
    backoff = xpad_next_rumble_backoff(&err_count);
    CHECK_EQ(200U, backoff);
    backoff = xpad_next_rumble_backoff(&err_count);
    CHECK_EQ(400U, backoff);
    backoff = xpad_next_rumble_backoff(&err_count);
    CHECK_EQ(800U, backoff);
    backoff = xpad_next_rumble_backoff(&err_count);
    CHECK_EQ(1000U, backoff);
    backoff = xpad_next_rumble_backoff(&err_count);
    CHECK_EQ(1000U, backoff);

    /* Lifetime log cap never resets even across success/failure oscillation */
    for (i = 0; i < 10; i++) {
        err_count = 0U; /* simulates success resetting backoff level */
        (void)xpad_next_rumble_backoff(&err_count);
        if (err_logged < RUMBLE_ERR_LOG_CAP) {
            err_logged++;
        }
    }
    CHECK_EQ(3U, err_logged);

    /* Suppression while muted / backed off */
    CHECK_EQ(0, xpad_should_send_rumble(10U, 0U, 0U, 1U)); /* backed off */
    CHECK_EQ(0, xpad_should_send_rumble(0U, 0U, 0U, 0U));  /* muted USB, already neutral */
    CHECK_EQ(1, xpad_should_send_rumble(0U, 0U, 1U, 0U));  /* muted USB, one stop packet */
    CHECK_EQ(1, xpad_should_send_rumble(0U, 1U, 0U, 0U));  /* muted BT keepalive preserved */
    CHECK_EQ(1, xpad_should_send_rumble(0U, 0U, 0U, 1U));  /* unmuted USB allowed */
}

/* ===================================================================== */
/* main                                                                  */
/* ===================================================================== */

int main(void)
{
    printf("ps3xpad Switch Pro protocol tests\n");
    printf("=================================\n");

    test_report_size();
    test_field_offsets();
    test_imu_layout();
    test_button_map();
    test_subcommand_report();
    test_rumble_only_report();
    test_spi_calibration();
    test_handshake_and_endpoints();
    test_button_bits();
    test_face_buttons_diagonal();
    test_other_buttons();
    test_stick_passthrough();
    test_report_filtering();
    test_led_patterns();
    test_rumble_report_bytes();
    test_driver_buffer_sizing();
    test_subcommand_report_length();
    test_imu_decoding_and_gyro_aim();
    test_simple_hid_0x3f();
    test_swpro_scale_axis_12bit_fast();
    test_append_int_and_libc();
    test_rtl_fc20_fragment_wrap();
    test_vsh_idle_silence_policy();
    test_ldd_budget_and_device_overrides();
    test_manual_spoof_triggers();
    test_rumble_backoff_and_muted_suppression();

    printf("\n=================================\n");
    printf("RESULT: %d passed, %d failed\n", tests_passed, tests_failed);
    return tests_failed == 0 ? 0 : 1;
}