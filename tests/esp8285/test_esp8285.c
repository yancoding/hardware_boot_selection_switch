#include <assert.h>
#include <string.h>

#include "esp8285.h"
#include "hardware/uart.h"
#include "wifi_config.h"

#define NOTIFY "+MQTTSUBRECV:0,\"boot-switch/pico-001/cmd\","
#define STATE "AT+MQTTPUB=0,\"boot-switch/pico-001/state\","
#define ONLINE "AT+MQTTPUB=0,\"boot-switch/pico-001/availability\",\"online\",0,1\r\n"

static uint8_t selection = '0';
static unsigned changes;
static bool initialized;
static const char *input;
static size_t remaining;
static char output[512];
static size_t written, budget;
static network_status_t status;
static uint32_t now = UINT32_MAX - 10;

uint8_t read_switch_value(void)
{
  return selection;
}

void set_boot_selection(uint8_t value)
{
  changes++;
  selection = value;
  esp8285_request_state();
}

void cdc_log(const char *message)
{
  assert(!strstr(message, "private") && !strstr(message, "secret"));
}

void uart_init(int port, unsigned baud)
{
  assert(port == uart0 && baud == 115200);
  initialized = true;
}

bool uart_is_readable(int port)
{
  assert(initialized && port == uart0);
  return remaining > 0;
}

char uart_getc(int port)
{
  assert(uart_is_readable(port));
  remaining--;
  return *input++;
}

bool uart_is_writable(int port)
{
  assert(initialized && port == uart0);
  return budget > 0;
}

void uart_putc_raw(int port, char c)
{
  assert(uart_is_writable(port) && written < sizeof(output) - 1);
  budget--;
  output[written++] = c;
  output[written] = '\0';
}

static void poll_uart(uint32_t elapsed_ms, size_t space)
{
  now += elapsed_ms;
  budget = space;
  status = esp8285_task(now);
}

static void receive(const char *data, size_t size)
{
  input = data;
  remaining = size;
  while (remaining) {
    size_t before = remaining;
    poll_uart(0, sizeof(output));
    assert(remaining < before && before - remaining <= 64);
  }
}

#define RX(text) receive(text, sizeof(text) - 1)

static void expect(const char *command)
{
  assert(strcmp(output, command) == 0);
  written = 0;
  output[0] = '\0';
}

static void next(const char *command)
{
  RX("OK\r\n");
  poll_uart(500, sizeof(output));
  expect(command);
}

int main(void)
{
  esp8285_init();
  poll_uart(0, 1);
  if (!WIFI_SSID[0]) {
    assert(!initialized && status == NETWORK_OFF);
    expect("");
    return 0;
  }
  expect("A");
  poll_uart(0, 8);
  expect("T\r\n");
  RX("ready\r\n");
  poll_uart(500, 32);  // board_millis() rolls over.
  expect("AT\r\n");

  // Neither a substring nor an unfinished line acknowledges a command.
  RX("BROKEN\r\nO");
  poll_uart(25, 32);
  expect("");
  RX("K\r\n");
  poll_uart(500, 32);
  expect("ATE0\r\n");
  next("AT+CWMODE=1\r\n");
  next("AT+CWJAP=\"private\",\"secret\"\r\n");
  RX("AT+CWJAP=\"private\",\"secret\"\r\nWIFI GOT IP\r\n");
  poll_uart(100, 32);
  expect("");
  next("AT+CIFSR\r\n");
  next("AT+MQTTUSERCFG=0,1,\"pico-001\",\"\",\"\",0,0,\"\"\r\n");
  assert(status == NETWORK_WIFI);
  next("AT+MQTTCONNCFG=0,120,0,\"boot-switch/pico-001/availability\",\"offline\",0,1\r\n");
  next("AT+MQTTCONN=0,\"192.168.5.102\",1883,0\r\n");
  next("AT+MQTTSUB=0,\"boot-switch/pico-001/cmd\",0\r\n");

  // Retained and fragmented notifications can precede the subscribe reply.
  RX(NOTIFY "7,wind");
  assert(!changes);
  RX("ows\r\nALREADY SUBSCRIBE\r\nOK\r\n");
  poll_uart(500, 128);
  expect(ONLINE);
  assert(selection == '1' && changes == 1);
  uint32_t online = now;
  next(STATE "\"windows\",0,1\r\n");
  RX(NOTIFY "6,ubuntu\r\n" NOTIFY "6,toggle\r\nOK\r\n" NOTIFY "6,togg");
  assert(status == NETWORK_MQTT && changes == 3 && selection == '1');
  RX("le\r\n");
  assert(changes == 4 && selection == '0');
  poll_uart(20, 128);
  expect(STATE "\"ubuntu\",0,1\r\n");
  RX("OK\r\n");

  char huge[500];
  memset(huge, 'x', sizeof(huge));
  receive(huge, sizeof(huge));
  RX(NOTIFY "6,toggle\r\n" NOTIFY "6,windows\r\n" NOTIFY "7,windows\0suffix\r\n"
     "+MQTTSUBRECV:0,\"elsewhere\",6,toggle\r\n" NOTIFY "17,\nWIFI DISCONNECT\n\r\n");
  poll_uart(100, 128);
  assert(changes == 4 && status == NETWORK_MQTT);
  expect("");
  RX(NOTIFY "9999,dropped");
  poll_uart(1000, 128);  // Resynchronize after an incomplete payload.
  RX(NOTIFY "6,status\r\n");
  expect(STATE "\"ubuntu\",0,1\r\n");
  RX("OK\r\n");
  poll_uart(online + 29999 - now, 128);
  expect("");
  poll_uart(1, 128);
  expect(ONLINE);
  next("");

  // A disconnect during TX must not let a stale OK bypass the backoff.
  esp8285_request_state();
  poll_uart(0, 2);
  expect("AT");
  RX("+MQTTDISCONNECTED:0\r\nOK\r\n");
  expect("\r\n");
  assert(status == NETWORK_WIFI);
  poll_uart(999, 128);
  expect("");
  poll_uart(1, 128);
  expect("AT+MQTTCLEAN=0\r\n");
  RX("ERROR\r\n");  // No session to clean.
  poll_uart(500, 128);
  expect("AT+MQTTUSERCFG=0,1,\"pico-001\",\"\",\"\",0,0,\"\"\r\n");
  RX("WIFI DISCONNECT\r\nERROR\r\n");
  assert(status == NETWORK_OFF);
  poll_uart(2000, 128);
  expect("AT\r\n");
  poll_uart(5000, 128);
  assert(status == NETWORK_OFF);
  poll_uart(3999, 128);
  expect("");
  poll_uart(1, 128);
  expect("AT\r\n");

  // Replay AP failures seen on hardware. Backoff cannot grow indefinitely.
  const uint32_t delays[] = {8000, 16000, 30000, 30000};
  for (size_t i = 0; i < sizeof(delays) / sizeof(delays[0]); i++) {
    next("ATE0\r\n");
    next("AT+CWMODE=1\r\n");
    next("AT+CWJAP=\"private\",\"secret\"\r\n");
    RX("+CWJAP:1\r\nERROR\r\n");
    assert(status == NETWORK_OFF);
    poll_uart(delays[i] - 1, 128);
    expect("");
    poll_uart(1, 128);
    expect("AT\r\n");
  }
  return 0;
}
