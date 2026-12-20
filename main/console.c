/*
 * Serial console for trying KATANA parameters one at a time from the monitor.
 *
 *   list <text>          parameters whose name contains <text>, with address and last known value
 *   get <name>           read one parameter from the amp
 *   set <name> <value>   write one parameter (decimal, or 0x.. hex), then read it back
 *   read <addr> <size>   raw RQ1, address as 8 hex digits (60000057)
 *   write <addr> <b..>   raw DT1, data bytes in hex (write 60000057 46)
 *   channel <0-6>        Panel, A1-A3, B1-B3
 *   patch                read the whole active patch again
 *   sweep [text]         for every parameter (or those matching <text>): read it, change it by one
 *                        step, read it back, restore it; one CSV line per parameter
 *   link                 one LINK line: connection state, LED state and counters
 *   link drop            disconnect from the amp as if the link was lost (the bridge reconnects)
 *   link forget          delete the stored pairing with the amp (the next connection pairs again)
 *   restart              restart the N8
 *   scan log on|off      log every Bluetooth device the N8 hears while scanning
 */
#include "console.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ble_central.h"
#include "bridge.h"
#include "esp_console.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "status_led.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static size_t linear(uint8_t block, uint8_t offset)
{
    return ((size_t)block << 7) | (offset & 0x7F);
}

static bool parse_long(const char *s, long *out)
{
    char *end = NULL;
    long v = strtol(s, &end, 0);
    if (!s[0] || *end) {
        return false;
    }
    *out = v;
    return true;
}

static bool parse_addr(const char *s, roland_addr_t *out)
{
    if (strlen(s) != 8) {
        return false;
    }
    for (int i = 0; i < 4; i++) {
        char two[3] = {s[2 * i], s[2 * i + 1], 0};
        char *end = NULL;
        long v = strtol(two, &end, 16);
        if (*end || v < 0 || v > 0x7F) {
            return false;
        }
        out->bytes[i] = (uint8_t)v;
    }
    return true;
}

static bool require_link(void)
{
    if (!ble_central_is_ready()) {
        printf("not connected to the amp yet\n");
        return false;
    }
    return true;
}

static int send_rq1(roland_addr_t addr, uint32_t size)
{
    uint8_t buf[32];
    size_t n = roland_build_rq1(buf, sizeof(buf), ROLAND_DEFAULT_DEVICE_ID, bridge_model(), addr, size);
    return (n && ble_central_send(buf, n) == ESP_OK) ? 0 : 1;
}

static int send_dt1(roland_addr_t addr, const uint8_t *data, size_t len)
{
    uint8_t buf[64];
    size_t n = roland_build_dt1(buf, sizeof(buf), ROLAND_DEFAULT_DEVICE_ID, bridge_model(), addr, data, len);
    return (n && ble_central_send(buf, n) == ESP_OK) ? 0 : 1;
}

/* Request a parameter and wait up to 1 s for the amp's answer to land in the patch copy. */
static int read_param(const katana_param_t *p)
{
    katana_patch_t *patch = bridge_patch();
    size_t a = linear(p->block, p->offset);
    for (size_t i = 0; i < p->size; i++) {
        patch->known[a + i] = false;
    }
    if (send_rq1(katana_param_addr(p), p->size)) {
        return -1;
    }
    for (int t = 0; t < 20; t++) {
        vTaskDelay(pdMS_TO_TICKS(50));
        int v = katana_patch_value(patch, p);
        if (v >= 0) {
            return v;
        }
    }
    return -1;
}

static void print_param(const katana_param_t *p, int value)
{
    if (value >= 0) {
        printf("%-34s 60 00 %02X %02X  = %d (0x%02X)%s\n", p->name, p->block, p->offset, value, value,
               p->mk1 ? "" : "  [not on MkI]");
    } else {
        printf("%-34s 60 00 %02X %02X  = ?%s\n", p->name, p->block, p->offset, p->mk1 ? "" : "  [not on MkI]");
    }
}

static int cmd_list(int argc, char **argv)
{
    const char *filter = argc > 1 ? argv[1] : "";
    int shown = 0;
    for (size_t i = 0; i < katana_param_count; i++) {
        const katana_param_t *p = &katana_params[i];
        if (strstr(p->name, filter)) {
            print_param(p, katana_patch_value(bridge_patch(), p));
            if (++shown % 16 == 0) {
                vTaskDelay(1); /* let the UART drain */
            }
        }
    }
    printf("%d of %u parameters\n", shown, (unsigned)katana_param_count);
    return 0;
}

static int cmd_get(int argc, char **argv)
{
    if (argc != 2) {
        printf("usage: get <name>   (find names with: list <text>)\n");
        return 1;
    }
    const katana_param_t *p = katana_param_find(argv[1]);
    if (!p) {
        printf("unknown parameter '%s'; try: list %s\n", argv[1], argv[1]);
        return 1;
    }
    if (!require_link()) {
        return 1;
    }
    int v = read_param(p);
    print_param(p, v);
    if (v < 0) {
        printf("no answer from the amp\n");
    }
    return v < 0;
}

static int cmd_set(int argc, char **argv)
{
    long v;
    if (argc != 3 || !parse_long(argv[2], &v)) {
        printf("usage: set <name> <value>\n");
        return 1;
    }
    const katana_param_t *p = katana_param_find(argv[1]);
    if (!p) {
        printf("unknown parameter '%s'; try: list %s\n", argv[1], argv[1]);
        return 1;
    }
    long max = p->size == 2 ? 0x3FFF : 0x7F;
    if (v < 0 || v > max) {
        printf("value must be 0..%ld\n", max);
        return 1;
    }
    if (!require_link()) {
        return 1;
    }
    uint8_t data[2];
    size_t len = 0;
    if (p->size == 2) {
        data[len++] = (uint8_t)((v >> 7) & 0x7F);
    }
    data[len++] = (uint8_t)(v & 0x7F);
    if (send_dt1(katana_param_addr(p), data, len)) {
        printf("send failed\n");
        return 1;
    }
    vTaskDelay(pdMS_TO_TICKS(100));
    int now = read_param(p);
    print_param(p, now);
    if (now != v) {
        printf("the amp did not take the value (reads back %d)\n", now);
        return 1;
    }
    return 0;
}

static int cmd_read(int argc, char **argv)
{
    roland_addr_t addr;
    long size;
    if (argc != 3 || !parse_addr(argv[1], &addr) || !parse_long(argv[2], &size) || size < 1 || size > 128) {
        printf("usage: read <8 hex digits> <size 1..128>, e.g. read 60000057 1\n");
        return 1;
    }
    if (!require_link()) {
        return 1;
    }
    return send_rq1(addr, (uint32_t)size); /* the amp's answer is logged as 'amp: ...' */
}

static int cmd_write(int argc, char **argv)
{
    roland_addr_t addr;
    uint8_t data[16];
    if (argc < 3 || argc - 2 > (int)sizeof(data) || !parse_addr(argv[1], &addr)) {
        printf("usage: write <8 hex digits> <hex byte> [hex byte ...], e.g. write 60000057 46\n");
        return 1;
    }
    for (int i = 2; i < argc; i++) {
        char *end = NULL;
        long v = strtol(argv[i], &end, 16);
        if (*end || v < 0 || v > 0x7F) {
            printf("'%s' is not a hex byte 00..7F\n", argv[i]);
            return 1;
        }
        data[i - 2] = (uint8_t)v;
    }
    if (!require_link()) {
        return 1;
    }
    return send_dt1(addr, data, (size_t)(argc - 2));
}

static int cmd_channel(int argc, char **argv)
{
    long ch;
    if (argc != 2 || !parse_long(argv[1], &ch) || ch < 0 || ch > 6) {
        printf("usage: channel <0..6>   0 = Panel, 1-3 = A1-A3, 4-6 = B1-B3\n");
        return 1;
    }
    if (!require_link()) {
        return 1;
    }
    uint8_t buf[32];
    size_t n = katana_build_select_channel(buf, sizeof(buf), bridge_model(), (uint8_t)ch);
    return ble_central_send(buf, n) == ESP_OK ? 0 : 1;
}

static int cmd_patch(int argc, char **argv)
{
    if (!require_link()) {
        return 1;
    }
    bridge_reread_patch();
    printf("reading the patch; wait for the 'patch ...' line\n");
    return 0;
}

static int write_param(const katana_param_t *p, int v)
{
    uint8_t data[2];
    size_t len = 0;
    if (p->size == 2) {
        data[len++] = (uint8_t)((v >> 7) & 0x7F);
    }
    data[len++] = (uint8_t)(v & 0x7F);
    return send_dt1(katana_param_addr(p), data, len);
}

static int cmd_sweep(int argc, char **argv)
{
    const char *filter = argc > 1 ? argv[1] : "";
    if (!require_link()) {
        return 1;
    }
    bridge_set_quiet(true);
    printf("SWEEP,name,address,size,mk1,original,test,read_back,restored,result\n");
    int counts[5] = {0}; /* works, no_answer, not_accepted, restore_failed, link_lost */
    static const char *const RESULT[] = {"works", "no_answer", "not_accepted", "restore_failed", "link_lost"};
    int done = 0;
    for (size_t i = 0; i < katana_param_count; i++) {
        const katana_param_t *p = &katana_params[i];
        if (!strstr(p->name, filter)) {
            continue;
        }
        if (!ble_central_is_ready()) {
            counts[4]++;
            printf("SWEEP,%s,6000%02X%02X,%u,%d,,,,,link_lost\n", p->name, p->block, p->offset, p->size, p->mk1);
            break;
        }
        int max = p->size == 2 ? 0x3FFF : 0x7F;
        int orig = read_param(p);
        int test = -1, back = -1, restored = -1, result;
        if (orig < 0) {
            result = 1;
        } else {
            /* Try one step up; if the amp refuses (often: already at its maximum), one step down. */
            int tries[2] = {orig < max ? orig + 1 : orig - 1, orig > 0 ? orig - 1 : -1};
            for (int k = 0; k < 2 && tries[k] >= 0; k++) {
                test = tries[k];
                write_param(p, test);
                vTaskDelay(pdMS_TO_TICKS(60));
                back = read_param(p);
                if (back != orig) {
                    break; /* accepted (or changed to something else): restore below */
                }
            }
            write_param(p, orig);
            vTaskDelay(pdMS_TO_TICKS(60));
            restored = read_param(p);
            if (restored != orig) { /* one more try */
                write_param(p, orig);
                vTaskDelay(pdMS_TO_TICKS(100));
                restored = read_param(p);
            }
            result = restored != orig ? 3 : (back == test ? 0 : 2);
        }
        counts[result]++;
        done++;
        printf("SWEEP,%s,6000%02X%02X,%u,%d,%d,%d,%d,%d,%s\n", p->name, p->block, p->offset, p->size, p->mk1, orig,
               test, back, restored, RESULT[result]);
    }
    bridge_set_quiet(false);
    printf("SWEEP DONE: %d parameters, works %d, no_answer %d, not_accepted %d, restore_failed %d, link_lost %d\n",
           done, counts[0], counts[1], counts[2], counts[3], counts[4]);
    return 0;
}

static int cmd_link(int argc, char **argv)
{
    if (argc >= 2 && strcmp(argv[1], "drop") == 0) {
        esp_err_t err = ble_central_drop();
        printf("LINK DROP %s\n", err == ESP_OK ? "ok" : "not connected");
        return err == ESP_OK ? 0 : 1;
    }
    if (argc >= 2 && strcmp(argv[1], "forget") == 0) {
        esp_err_t err = ble_central_forget();
        printf("LINK FORGET %s\n", err == ESP_OK ? "ok" : "no amp known yet");
        return err == ESP_OK ? 0 : 1;
    }
    if (argc >= 2) {
        printf("usage: link [drop|forget]\n");
        return 1;
    }
    ble_central_info_t i;
    ble_central_info(&i);
    printf("LINK connected=%d ready=%d encrypted=%d bonded=%d mtu=%u interval=%u led=%s connects=%u drops=%u "
           "failed_attempts=%u last_reason=0x%x uptime=%lld\n",
           i.connected, i.ready, i.encrypted, i.bonded, i.mtu, i.interval, status_name(status_led_get()), i.connects,
           i.drops, i.failed_attempts, (unsigned)i.last_reason, (long long)(esp_timer_get_time() / 1000000));
    return 0;
}

static int cmd_scan(int argc, char **argv)
{
    if (argc == 3 && strcmp(argv[1], "log") == 0 && (strcmp(argv[2], "on") == 0 || strcmp(argv[2], "off") == 0)) {
        ble_central_scan_log(strcmp(argv[2], "on") == 0);
        return 0;
    }
    printf("usage: scan log on|off\n");
    return 1;
}

static int cmd_restart(int argc, char **argv)
{
    printf("RESTART\n");
    fflush(stdout);
    vTaskDelay(pdMS_TO_TICKS(100));
    esp_restart();
    return 0;
}

esp_err_t console_start(void)
{
    esp_console_repl_t *repl = NULL;
    esp_console_repl_config_t repl_config = ESP_CONSOLE_REPL_CONFIG_DEFAULT();
    repl_config.prompt = "katana>";
    repl_config.task_stack_size = 6144;
    esp_console_dev_uart_config_t uart_config = ESP_CONSOLE_DEV_UART_CONFIG_DEFAULT();
    esp_err_t err = esp_console_new_repl_uart(&uart_config, &repl_config, &repl);
    if (err != ESP_OK) {
        return err;
    }
    const esp_console_cmd_t cmds[] = {
        {.command = "list", .help = "List parameters whose name contains <text>", .hint = "<text>", .func = cmd_list},
        {.command = "get", .help = "Read one parameter from the amp", .hint = "<name>", .func = cmd_get},
        {.command = "set", .help = "Write one parameter, then read it back", .hint = "<name> <value>", .func = cmd_set},
        {.command = "read", .help = "Raw RQ1", .hint = "<addr 8 hex> <size>", .func = cmd_read},
        {.command = "write", .help = "Raw DT1", .hint = "<addr 8 hex> <hex bytes>", .func = cmd_write},
        {.command = "channel", .help = "Select channel: 0 Panel, 1-3 A1-A3, 4-6 B1-B3", .hint = "<0-6>",
         .func = cmd_channel},
        {.command = "patch", .help = "Read the whole active patch again", .hint = NULL, .func = cmd_patch},
        {.command = "sweep",
         .help = "Read, change by one step, read back and restore every parameter (or those matching <text>)",
         .hint = "[text]",
         .func = cmd_sweep},
        {.command = "link",
         .help = "Show the amp connection; 'link drop' disconnects (the bridge reconnects), 'link forget' deletes "
                 "the stored pairing",
         .hint = "[drop|forget]",
         .func = cmd_link},
        {.command = "restart", .help = "Restart the N8", .hint = NULL, .func = cmd_restart},
        {.command = "scan",
         .help = "'scan log on' logs every Bluetooth device the N8 hears (address, type, signal, name)",
         .hint = "log on|off",
         .func = cmd_scan},
    };
    for (size_t i = 0; i < sizeof(cmds) / sizeof(cmds[0]); i++) {
        ESP_ERROR_CHECK(esp_console_cmd_register(&cmds[i]));
    }
    esp_console_register_help_command();
    return esp_console_start_repl(repl);
}
