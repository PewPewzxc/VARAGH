#include "TcpDontFragment.h"

#ifdef SIMULATOR
void enableTcpDontFragment() {}
#else

#include <WiFi.h>
#include <esp_netif_net_stack.h>
#include <lwip/netif.h>
#include <lwip/tcpip.h>

namespace {
netif_output_fn originalOutput = nullptr;

err_t outputMarked(struct netif* interface, struct pbuf* packet, const ip4_addr_t* address) {
  markTcpDontFragment(static_cast<uint8_t*>(packet->payload), packet->len);
  return originalOutput(interface, packet, address);
}

void install(void*) {
  auto* station = static_cast<struct netif*>(esp_netif_get_netif_impl(WiFi.STA.netif()));
  if (!station || !station->output || station->output == outputMarked) return;
  originalOutput = station->output;
  station->output = outputMarked;
}
}  // namespace

void enableTcpDontFragment() { tcpip_callback(install, nullptr); }

#endif
