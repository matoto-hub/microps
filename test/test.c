#include <errno.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "driver/loopback.h"
#include "net.h"
#include "util.h"

#include "test.h"

/*
 * 終了フラグ
 */
static volatile sig_atomic_t terminate;

static struct net_device *dev;

/*
 * ダミーデバイス登録
 */
/*struct net_device *dummy_init(void) {
  struct net_device *dev;

  // メモリ確保
  dev = net_device_alloc();
  if (!dev) {
    errorf("net_device_alloc()failure");
    return NULL;
  }

  // ダミーデバイスの情報設定
  dev->type = NET_DEVICE_TYPE_DUMMY;
  dev->mtu = 128;
  dev->hlen = 0; //no header
  dev->alen = 0; //no address

  // デバイスの登録
  if (net_device_register(dev) == -1) {
    errorf("net_device_register()failure");
    return NULL;
  }
  infof("success, dev=%s", dev->name);
  return dev;
}
*/

/*
 * シグナルハンドラ
 */
static void on_signal(int signum) {
  (void)signum;
  terminate = 1;
}

/*
 * プロトコルスタックの初期化、起動、Crtl+Cの判定
 */
static int setup(void) {
  // シグナル設定用の構造体
  struct sigaction sa = {0};

  // シグナル受信時に実行するon_signal関数の登録
  sa.sa_handler = on_signal;

  // シグナル受信時の処理
  if (sigaction(SIGINT, &sa, NULL) == -1) {
    errorf("sigaction() %s", strerror(errno));
    return -1;
  }

  // プロトコルスタックの初期化
  infof("setup protocol stack...");
  if (net_init() == -1) {
    errorf("net_init() failure");
    return -1;
  }

  // ループバックデバイスの初期化・登録
  dev = loopback_init();
  if (!dev) {
    errorf("loopback_init()failure");
    return -1;
  }

  // 起動
  if (net_run() == -1) {
    errorf("net_run() failure");
    return -1;
  }

  return 0;
}

/*
 * 終了処理
 */
static int cleanup(void) {
  infof("cleanup protocol stack...");
  if (net_shutdown() == -1) {
    errorf("net_shutdown() failure");
    return -1;
  }
  return 0;
}

/*
 * メイン処理
 */
static int app_main(void) {
  debugf("press Ctrl+C to terminate");
  while (!terminate) {
    if (net_device_output(dev, NET_PROTOCOL_TYPE_IP, test_data,
                          sizeof(test_data), NULL) == -1) {
      errorf("net_device_output()failure");
      break;
    }

    sleep(1);
  }
  debugf("terminate");
  return 0;
}

/*
 * main関数
 */
int main(void) {
  int ret;

  // 初期設定
  if (setup() == -1) {
    errorf("setup() failure");
    return -1;
  }

  // メイン処理
  ret = app_main();

  // 終了処理
  if (cleanup() == -1) {
    errorf("cleanup() failure");
    return -1;
  }
  return ret;
}
