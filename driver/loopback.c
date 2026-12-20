#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "net.h"
#include "util.h"

#define LOOPBACK_MTU UINT16_MAX /* Maximum size of IP datagram */

/*
 * ループバックデバイスの出力ルーチン
 */
static int loopback_output(struct net_device *dev, uint16_t type,
                           const uint8_t *data, size_t len, const void *dst) {
  debugf("dev=%s,type=0x%04x,len=%zu", dev->name, type, len);
  debugdump(data, len);

  // ループバックなので入力に同じデータを入れる
  return net_input(type, data, len, dev);
}

/*
 * 制御ルーチンの関数ポインタの登録
 */
static struct net_device_ops loopback_ops = {
    .output = loopback_output,
};

/*
 * ループバックデバイスの初期化・登録ルーチン
 */
struct net_device *loopback_init(void) {
  struct net_device *dev;

  // ネットワークデバイスのオブジェクト生成(メモリの確保)
  dev = net_device_alloc();
  if (!dev) {
    errorf("net_device_alloc()failure");
    return NULL;
  }

  // ループバックデバイス用のパラメータ設定
  dev->type = NET_DEVICE_TYPE_LOOPBACK;
  dev->mtu = LOOPBACK_MTU;
  dev->flags = NET_DEVICE_FLAG_LOOPBACK;
  dev->hlen = 0; /*non header*/
  dev->alen = 0; /*non address*/
  dev->ops = &loopback_ops;

  // ネットワークデバイスの登録
  if (net_device_register(dev) == -1) {
    errorf("net_device_register()failure");
    return NULL;
  }

  infof("success,dev=%s", dev->name);
  return dev;
}
