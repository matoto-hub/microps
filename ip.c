#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "platform.h"

#include "ip.h"
#include "net.h"
#include "util.h"

#define IP_HDR_FLAG_MF 0x2000 /* more flagments flag */
#define IP_HDR_FLAG_DF 0x4000 /* don't flagment flag */
#define IP_HDR_FLAG_RF 0x8000 /* reserved */

#define IP_HDR_OFFSET_MASK 0x1fff

const ip_addr_t IP_ADDR_ANY = 0x00000000;       /* 0.0.0.0 */
const ip_addr_t IP_ADDR_BROADCAST = 0xffffffff; /* 255.255.255.255 */

/*
 * NOTE: if you want to add/delete the entries after net_run(),
 *       you need to protect these lists with a mutex.
 *       IPv4インターフェースの連結リストの先頭
 */
static struct ip_iface *ifaces;

/*
 * IPアドレスの文字列をバイナリに変換する関数
 */
int ip_addr_pton(const char *p, ip_addr_t *n) {
  // IPアドレスのどの部分から読み始め、読み終わるのか
  char *sp, *ep;
  // IPアドレスの区切り
  int idx;
  // 変換した値
  long ret;

  sp = (char *)p;
  for (idx = 0; idx < 4; idx++) {
    // 文字列から数値への変換
    // 数値として解釈できる部分を読み取り、数値として解釈できなくなった最初の文字のアドレスをepに格納
    ret = strtol(sp, &ep, 10);

    // 値の範囲のチェック
    if (ret < 0 || ret > 255) {
      return -1;
    }

    // 数値を読み取れたのかのチェック
    if (ep == sp) {
      return -1;
    }

    // idxの値(IPアドレスの区切り)のチェック
    if ((idx == 3 && *ep != '\0') || (idx != 3 && *ep != '.')) {
      return -1;
    }

    // バイナリに変換した値の格納
    ((uint8_t *)n)[idx] = ret;

    // IPアドレスの次の部分に移動する
    sp = ep + 1;
  }
  return 0;
}

/*
 * IPアドレスのバイナリを文字列に変換する関数
 */
char *ip_addr_ntop(ip_addr_t n, char *p, size_t size) {
  // IPv4アドレスを1バイトずつ読み取るためのポインタ
  uint8_t *u8;

  // 取得した32bit=4byteのアドレスを1バイト単位でアクセスできるポインタに変換
  u8 = (uint8_t *)&n;

  // IPアドレスの文字列生成
  snprintf(p, size, "%d.%d.%d.%d", u8[0], u8[1], u8[2], u8[3]);

  return p;
}

/*
 * IPインターフェイスの割当
 * (IPアドレス,サブネットマスク)
 */
struct ip_iface *ip_iface_alloc(const char *unicast, const char *netmask) {
  struct ip_iface *iface;

  // メモリの確保
  iface = memory_alloc(sizeof(*iface));
  if (!iface) {
    errorf("memory_alloc()failure");
    return NULL;
  }

  // ファミリの設定
  NET_IFACE(iface)->family = NET_IFACE_FAMILY_IP;

  // ユニキャストIPアドレスをバイナリにして設定
  if (ip_addr_pton(unicast, &(iface->unicast)) == -1) {
    errorf("ip_addr_pton()failure,addr=%s", unicast);
    memory_free(iface);
    return NULL;
  }

  // サブネットマスクをバイナリにして設定
  if (ip_addr_pton(netmask, &iface->netmask) == -1) {
    errorf("ip_addr_pton()failure,addr=%s", netmask);
    memory_free(iface);
    return NULL;
  }

  // ブロードキャストアドレスの計算,設定
  iface->broadcast = (iface->unicast & iface->netmask) | ~iface->netmask;
  return iface;
}

/*
 * NOTE: must not be call after net_run()
 * IPインターフェイス登録
 * (登録先のネットワークデバイス,登録したいIPインターフェイス)
 */
int ip_iface_register(struct net_device *dev, struct ip_iface *iface) {

  char addr1[IP_ADDR_STR_LEN];
  char addr2[IP_ADDR_STR_LEN];
  char addr3[IP_ADDR_STR_LEN];

  // IPインターフェースの情報を文字列に戻してログ出力
  infof("dev=%s,%s,%s,%s", dev->name,
        ip_addr_ntop(iface->unicast, addr1, sizeof(addr1)),
        ip_addr_ntop(iface->netmask, addr2, sizeof(addr2)),
        ip_addr_ntop(iface->broadcast, addr3, sizeof(addr3)));

  // ネットワークデバイスに紐づける
  if (net_device_add_iface(dev, NET_IFACE(iface)) == -1) {
    errorf("net_device_add_iface()failure");
    return -1;
  }

  // IPモジュールの連結リストに登録する
  iface->next = ifaces;
  ifaces = iface;

  return 0;
}

/*
 * IPインターフェイスの検索
 * (検索したいIPv4アドレスのバイナリ値)
 */
struct ip_iface *ip_iface_select(ip_addr_t addr) {
  struct ip_iface *entry;

  for (entry = ifaces; entry; entry = entry->next) {
    if (entry->unicast == addr) {
      break;
    }
  }

  // 見つけたIPインターフェースの構造体のアドレスを返す
  return entry;
}

/*
 * IPパケットの詳細出力
 * (IPパケットの先頭アドレス,データの長さ)
 */
static void ip_print(const uint8_t *data, size_t len) {

  // パケットの先頭アドレス
  // Version, Header len(4バイト単位), Header len
  struct ip_hdr *hdr;
  uint8_t v, hl, hlen;
  uint16_t total, offset;
  char addr[IP_ADDR_STR_LEN];

  // ストリームロック(割込みを防ぐ)
  flockfile(stderr);

  // IPパケットのバイト列をIPヘッダ構造体のポインタ型にキャスト
  hdr = (struct ip_hdr *)data;

  // バージョンとヘッダー長の取り出し
  v = hdr->vhl >> 4;
  hl = hdr->vhl & 0x0f;
  hlen = hl << 2; // x4

  /* ログ(ヘッダーの内容)の出力 */
  fprintf(stderr, "vhl:0x%02x[v:%u,hl:%u(%u)]\n", hdr->vhl, v, hl, hlen);
  // type of service
  fprintf(stderr, "tos:0x%02x\n", hdr->tos);

  // IPパケット全体の長さ
  // ネットワークバイトオーダーからリトルエンディアンにする
  total = ntoh16(hdr->total);
  fprintf(stderr, "total:%u(payload:%u)\n", total, total - hlen);

  fprintf(stderr, "id:%u\n", ntoh16(hdr->id));

  // フラグ(上位3ビット)とフラグメントオフセット(下位13ビット)
  offset = ntoh16(hdr->offset);
  fprintf(stderr, "offset:0x%04x[flags=%x,offset=%u]\n", offset, offset >> 13,
          offset & IP_HDR_OFFSET_MASK);

  fprintf(stderr, "ttl:%u\n", hdr->ttl);
  fprintf(stderr, "protocol:%u\n", hdr->protocol);
  fprintf(stderr, "sum:0x%04x\n", ntoh16(hdr->sum));
  fprintf(stderr, "src:%s\n", ip_addr_ntop(hdr->src, addr, sizeof(addr)));
  fprintf(stderr, "dst:%s\n", ip_addr_ntop(hdr->dst, addr, sizeof(addr)));

#ifdef HEXDUMP
  hexdump(stderr, data, len);
#endif

  funlockfile(stderr);
}

/*IPv4の入力ハンドラ(固有の操作)
 * net_protocol_handler_tと同じ形で作る
 * (IPパッケトの先頭アドレス,バイト長,受信したネットワークデバイス)
 */
static void ip_input(const uint8_t *data, size_t len, struct net_device *dev) {

  // パケットの先頭アドレス
  // バージョン
  // ヘッダー長、パケット全体の長さ、フラグとフラグメントオフセット
  struct ip_hdr *hdr;
  uint8_t v;
  uint16_t hlen, total, offset;
  struct ip_iface *iface;
  char addr[IP_ADDR_STR_LEN];

  // ダンプ
  debugf("dev=%s,len=%zu", dev->name, len);

  // 最小データ長のチェック
  if (len < IP_HDR_SIZE_MIN) {
    errorf("too short");
    return;
  }

  hdr = (struct ip_hdr *)data;

  // バージョンのチェック
  v = hdr->vhl >> 4;
  if (v != IP_VERSION_IPV4) {
    errorf("ip version error:v=%u", v);
    return;
  }

  // ヘッダー長のチェック
  hlen = (hdr->vhl & 0x0f) << 2;
  if (len < hlen) {
    errorf("header length error:len = %zu < hlen=%u", len, hlen);
    return;
  }

  // チェックサム
  if (cksum16((uint16_t *)hdr, hlen, 0) != 0) {
    errorf("checksum error");
    return;
  }

  // パケット長のチェック
  total = ntoh16(hdr->total);
  if (len < total) {
    errorf("total length error:len=%u", len, total);
    return;
  }

  // フラグメントのチェック
  offset = ntoh16(hdr->offset);
  if (offset & IP_HDR_FLAG_MF || offset & IP_HDR_OFFSET_MASK) {
    errorf("fragments does not support");
    return;
  }

  iface = (struct ip_iface *)net_device_get_iface(dev, NET_IFACE_FAMILY_IP);

  if (!iface) {
    /*ignore*/
    return;
  }
  if (hdr->dst != iface->unicast) {
    if (hdr->dst != iface->broadcast && hdr->dst != IP_ADDR_BROADCAST) {
      /*ignore:for other host*/
      return;
    }
  }
  debugf("permit,dev=%s,iface=%s", dev->name,
         ip_addr_ntop(iface->unicast, addr, sizeof(addr)));

  ip_print(data, total);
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
