#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "platform.h"

#include "ip.h"
#include "net.h"
#include "util.h"

/*
 * プロトコルを管理する構造体
 */
struct net_protocol {
  struct net_protocol *next;
  uint16_t type;
  net_protocol_handler_t handler;
};

/*
 * NOTE: if you want to add/delete the entries after net_run(),
 *       you need to protect these lists with a lock.
 */
// ネットワークデバイスの構造体のポインタ変数宣言
static struct net_device *devices;
// プロトコルの構造体のポインタ変数宣言
static struct net_protocol *protocols;

/*
 * ネットワークデバイス構造体のメモリ確保
 */
struct net_device *net_device_alloc(void) {
  struct net_device *dev;

  dev = memory_alloc(sizeof(*dev));
  if (!dev) {
    errorf("memory_alloc()failure");
    return NULL;
  }
  return dev;
}

/*
 * NOTE: must not be call after net_run()
 */
/*
 * ネットワークデバイス構造体のリストへの登録
 */
int net_device_register(struct net_device *dev) {
  static unsigned int index = 0;

  dev->index = index++;
  snprintf(dev->name, sizeof(dev->name), "net%d", dev->index);
  dev->next = devices;
  devices = dev;
  infof("success, dev=%s,type=0x%04x", dev->name, dev->type);
  return 0;
}

/*
 * ネットワークデバイスの起動
 */
static int net_device_open(struct net_device *dev) {
  infof("dev=%s", dev->name);
  // 起動フラグ確認
  if (NET_DEVICE_IS_UP(dev)) {
    errorf("already opened,dev=%s", dev->name);
    return -1;
  }

  // デバイスの起動
  if (dev->ops->open) {
    if (dev->ops->open(dev) == -1) {
      errorf("failure,dev=%s", dev->name);
      return -1;
    }
  }

  // 起動フラグを立てる
  dev->flags |= NET_DEVICE_FLAG_UP;

  return 0;
}

/*
 * ネットワークデバイスの停止
 */
static int net_device_close(struct net_device *dev) {
  infof("dev=%s", dev->name);
  // 停止フラグ確認
  if (!NET_DEVICE_IS_UP(dev)) {
    errorf("not open, dev=%s", dev->name);
    return -1;
  }

  // デバイスの停止
  if (dev->ops->close) {
    if (dev->ops->close(dev) == -1) {
      errorf("not open,dev=%s", dev->name);
      return -1;
    }
  }

  // 起動フラグを下げる
  dev->flags &= ~NET_DEVICE_FLAG_UP;
  return 0;
}

/*
 * プロトコルスタックからネットワークデバイスへデータを出力する
 * (使用するデバイス、プロトコル、データのアドレス、データのサイズ、宛先アドレス)
 */
int net_device_output(struct net_device *dev, uint16_t type,
                      const uint8_t *data, size_t len, const void *dst) {

  debugf("dev=%s,type=0x%04x,len=%zu", dev->name, type, len);
  // データのダンプ
  debugdump(data, len);

  // デバイスの起動確認
  if (!NET_DEVICE_IS_UP(dev)) {
    errorf("not opened,dev=%s", dev->name);
    return -1;
  }

  // データの長さMTUチェック
  if (dev->mtu < len) {
    errorf("too long,dev=%s,mtu=%u,len=%zu", dev->name, dev->mtu, len);
    return -1;
  }

  // データの出力
  if (!dev->ops->output) {
    errorf("output callback function is not set,dev=%s", dev->name);
    return -1;
  }
  if (dev->ops->output(dev, type, data, len, dst) == -1) {
    errorf("failure,dev=%s,len=%zu", dev->name, len);
    return -1;
  }
  return 0;
}

/*
 * NOTE: must not be call after net_run()
 * ネットワークデバイスにインターフェイスを紐づけ
 * (インターフェイスを登録する対処のデバイス、登録したいインターフェイス)
 */
int net_device_add_iface(struct net_device *dev, struct net_iface *iface) {

  // 登録済みのインターフェイスを探索
  struct net_iface *entry;

  for (entry = dev->ifaces; entry; entry = entry->next) {
    if (entry->family == iface->family) {
      /*
       * NOTE:For simplicity. only one iface can be added per family.
       */

      errorf("already exists, dv=%s, family=%d", dev->name, entry->family);
      return -1;
    }
  }

  // インターフェイスの登録
  iface->next = dev->ifaces;
  iface->dev = dev;
  dev->ifaces = iface;
  infof("success,dev=%s", dev->name);
  return 0;
}

/*
 * ネットワークデバイスに紐づけられているインターフェイスの取得
 */
struct net_iface *net_device_get_iface(struct net_device *dev, int family) {
  struct net_iface *entry;

  for (entry = dev->ifaces; entry; entry = entry->next) {
    if (entry->family == family) {
      break;
    }
  }
  return entry;
}

/*
 * NOTE: must not be call after net_run()
 * プロトコルスタックにプロトコルを登録する関数
 * type:登録するプロトコルの番号,handler:パケットを受信したときに実行する関数
 */
int net_protocol_register(uint16_t type, net_protocol_handler_t handler) {
  struct net_protocol *proto;

  // 登録済みのプロトコルを探す
  proto = protocols;

  while (proto != NULL) {
    if (type == proto->type) {
      errorf("already registered, type=0x%04x", proto->type);
      return -1;
    }
    proto = proto->next;
  }

  // メモリの確保
  proto = memory_alloc(sizeof(*proto));
  if (!proto) {
    errorf("memory_alloc()failure");
    return -1;
  }

  // プロトコルの情報設定
  proto->type = type;
  proto->handler = handler;
  // プロトコル連結リストへの登録
  proto->next = protocols;
  protocols = proto;

  infof("success, type=0x%04x", type);
  return 0;
}

/*
 * ネットワークデバイスからプロトコルスタックへデータの入力
 * 入力パケットの(プロトコル、バイト列、長さ、入力を行うデバイスのポインタ)
 */
int net_input(uint16_t type, const uint8_t *data, size_t len,
              struct net_device *dev) {
  struct net_protocol *proto;

  // データのダンプ
  debugf("dev=%s,type=0x%04x,len=%zu", dev->name, type, len);
  debugdump(data, len);

  // 対応するプロトコルの存在確認
  for (proto = protocols; proto; proto = proto->next) {
    if (proto->type == type) {
      // プロトコル固有の受信関数を実行
      proto->handler(data, len, dev);
      return 0;
    }
  }
  /*unsupported protocols*/
  return 0;
}

/*
 *プロトコルスタックの初期化
 */
int net_init(void) {
  infof("initialize...");

  // プラットフォーム(乱数)の初期化
  if (platform_init() == -1) {
    errorf("platform_init() failure");
    return -1;
  }

  // IPv4の初期化
  if (ip_init() == -1) {
    errorf("ip_init()failure");
    return -1;
  }

  infof("success");
  return 0;
}

/*
 * プロトコルスタックの起動
 */
int net_run(void) {
  struct net_device *dev;

  infof("startup...");
  if (platform_run() == -1) {
    errorf("platform_run() failure");
    return -1;
  }

  // デバイスリストの一斉起動
  dev = devices;
  while (dev != NULL) {
    net_device_open(dev);
    dev = dev->next;
  }

  infof("success");
  return 0;
}

/*
 * プロトコルスタックの終了
 */
int net_shutdown(void) {
  struct net_device *dev;

  infof("shutting down...");
  if (platform_shutdown() == -1) {
    warnf("platform_shutdown() failure");
  }

  // デバイスリストの一斉停止
  dev = devices;
  while (dev != NULL) {
    net_device_close(dev);
    dev = dev->next;
  }

  infof("success");
  return 0;
}
