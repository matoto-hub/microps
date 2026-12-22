#include <stddef.h>
#include <stdint.h>

#include "ip.h"
#include "net.h"
#include "util.h"

/*IPv4の入力ハンドラ
 * net_protocol_handler_tと同じ形で作る
 */
static void ip_input(const uint8_t *data, size_t len, struct net_device *dev) {
  // ダンプ
  debugf("dev=%s,len=%zu", dev->name, len);
  debugdump(data, len);
}

// 初期化関数IPv4
int ip_init(void) {
  // IPV4と入力ハンドラの登録
  if (net_protocol_register(NET_PROTOCOL_TYPE_IP, ip_input) == -1) {
    errorf("net_protocol_register()failure");
    return -1;
  }
  return 0;
}
