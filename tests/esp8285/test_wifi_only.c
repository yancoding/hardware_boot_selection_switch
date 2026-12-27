#include <assert.h>
#include <string.h>

#include "esp8285.h"
#include "hardware/uart.h"

static const char *input;
static char output[128];
static size_t written;
static bool initialized;
static bool saw_rssi;
static uint32_t now;
static network_status_t status;

void cdc_log(const char *message)
{
  assert(!strstr(message, "private") && !strstr(message, "secret"));
  assert(!strstr(message, "aa:bb:cc:dd:ee:ff"));
  if (strstr(message, "RSSI -58 dBm")) {
    saw_rssi = true;
  }
}

void uart_init(int port, unsigned baud)
{
  assert(port == uart0 && baud == 115200);
  initialized = true;
}

bool uart_is_readable(int port)
{
  assert(initialized && port == uart0);
  return *input != '\0';
}

char uart_getc(int port)
{
  assert(uart_is_readable(port));
  return *input++;
}

bool uart_is_writable(int port)
{
  assert(initialized && port == uart0);
  return true;
}

void uart_putc_raw(int port, char byte)
{
  assert(uart_is_writable(port) && written < sizeof(output) - 1);
  output[written++] = byte;
  output[written] = '\0';
}

static void poll_uart(uint32_t elapsed_ms, const char *data)
{
  now += elapsed_ms;
  input = data;
  do {
    const char *before = input;
    status = esp8285_task(now);
    assert(!*input || before != input);
  } while (*input);
}

static void expect(const char *command)
{
  assert(strcmp(output, command) == 0);
  written = 0;
  output[0] = '\0';
}

int main(void)
{
  esp8285_init();
  const char *setup[] = {
    "AT\r\n", "ATE0\r\n", "AT+CWMODE=1\r\n", "AT+CWJAP=\"private\",\"secret\"\r\n",
  };
  for (size_t i = 0; i < sizeof(setup) / sizeof(setup[0]); i++) {
    if (i) poll_uart(0, "OK\r\n");
    poll_uart(1000, "");
    expect(setup[i]);
  }
  poll_uart(0, "AT+CWJAP=\"private\",\"secret\"\r\nWIFI CONNECTED\r\nWIFI GOT IP\r\nOK\r\n");
  assert(status == NETWORK_WIFI);

  // Simulate ten minutes. A button press must not trigger any MQTT traffic.
  esp8285_request_state();
  for (unsigned sample = 0; sample < 60; sample++) {
    poll_uart(500, "");
    expect("AT+CWJAP?\r\n");
    saw_rssi = false;
    poll_uart(0, "+CWJAP:\"private\",\"aa:bb:cc:dd:ee:ff\",1,-");
    poll_uart(0, "58,0,1,3,0,0\r\nOK\r\n");
    assert(saw_rssi);
    poll_uart(9500, "");
    expect("");
    assert(status == NETWORK_WIFI);
  }

  // The ESP can reconnect autonomously. Never force another join.
  poll_uart(0, "WIFI DISCONNECT\r\n");
  assert(status == NETWORK_OFF);
  poll_uart(500, "");
  expect("AT+CWJAP?\r\n");
  poll_uart(0, "No AP\r\nOK\r\n");
  assert(status == NETWORK_OFF);
  poll_uart(3000, "");
  expect("");
  poll_uart(0, "WIFI CONNECTED\r\nWIFI GOT IP\r\n");
  assert(status == NETWORK_WIFI);
  expect("");
  return 0;
}
