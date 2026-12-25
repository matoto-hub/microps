#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

#include "platform.h"

#include "util.h"

/*
 * Logging
 */

int lprintf(FILE *fp, int level, const char *file, int line, const char *func,
            const char *fmt, ...) {
  struct timeval tv;
  struct tm tm;
  char timestamp[32];
  int n = 0;
  va_list ap;

  flockfile(fp);
  gettimeofday(&tv, NULL);
  strftime(timestamp, sizeof(timestamp), "%T", localtime_r(&tv.tv_sec, &tm));
  n += fprintf(fp, "%s.%03d [%c] %s: ", timestamp, (int)(tv.tv_usec / 1000),
               level, func);
  va_start(ap, fmt);
  n += vfprintf(fp, fmt, ap);
  va_end(ap);
  n += fprintf(fp, " (%s:%d)\n", file, line);
  funlockfile(fp);
  return n;
}

void hexdump(FILE *fp, const void *data, size_t size) {
  unsigned char *src;
  int offset, index;

  flockfile(fp);
  src = (unsigned char *)data;
  fprintf(fp, "+------+-------------------------------------------------+------"
              "------------+\n");
  for (offset = 0; offset < (int)size; offset += 16) {
    fprintf(fp, "| %04x | ", offset);
    for (index = 0; index < 16; index++) {
      if (offset + index < (int)size) {
        fprintf(fp, "%02x ", 0xff & src[offset + index]);
      } else {
        fprintf(fp, "   ");
      }
    }
    fprintf(fp, "| ");
    for (index = 0; index < 16; index++) {
      if (offset + index < (int)size) {
        if (isascii(src[offset + index]) && isprint(src[offset + index])) {
          fprintf(fp, "%c", src[offset + index]);
        } else {
          fprintf(fp, ".");
        }
      } else {
        fprintf(fp, " ");
      }
    }
    fprintf(fp, " |\n");
  }
  fprintf(fp, "+------+-------------------------------------------------+------"
              "------------+\n");
  funlockfile(fp);
}

/*
 * Queue
 */

void queue_init(struct queue *queue) {
  queue->head = NULL;
  queue->tail = NULL;
  queue->num = 0;
}

struct queue_entry *queue_push(struct queue *queue, struct queue_entry *entry) {
  if (!queue || !entry) {
    return NULL;
  }
  entry->next = NULL;
  if (queue->tail) {
    queue->tail->next = entry;
  }
  queue->tail = entry;
  if (!queue->head) {
    queue->head = entry;
  }
  queue->num++;
  return entry;
}

struct queue_entry *queue_pop(struct queue *queue) {
  struct queue_entry *entry;

  if (!queue || !queue->head) {
    return NULL;
  }
  entry = queue->head;
  queue->head = entry->next;
  if (!queue->head) {
    queue->tail = NULL;
  }
  queue->num--;
  return entry;
}

struct queue_entry *queue_peek(struct queue *queue) {
  if (!queue || !queue->head) {
    return NULL;
  }
  return queue->head;
}

void queue_foreach(struct queue *queue, queue_func_t func, void *arg) {
  struct queue_entry *entry;

  if (!queue || !func) {
    return;
  }
  for (entry = queue->head; entry; entry = entry->next) {
    func(arg, entry);
  }
}

/*
 * Byteorder
 */

#ifndef __BIG_ENDIAN
#define __BIG_ENDIAN 4321
#endif
#ifndef __LITTLE_ENDIAN
#define __LITTLE_ENDIAN 1234
#endif

static int endian;

static int byteorder(void) {
  uint32_t x = 0x00000001;

  return *(uint8_t *)&x ? __LITTLE_ENDIAN : __BIG_ENDIAN;
}

/*
 * 上位8ビットと下位8ビットを入れ返える
 */
static uint16_t byteswap16(uint16_t v) {
  return (v & 0x00ff) << 8 | (v & 0xff00) >> 8;
}

static uint32_t byteswap32(uint32_t v) {
  return (v & 0x000000ff) << 24 | (v & 0x0000ff00) << 8 |
         (v & 0x00ff0000) >> 8 | (v & 0xff000000) >> 24;
}

/*
 * ネットワークバイトオーダーからリトルエンディアンにする(2バイト)
 */
uint16_t hton16(uint16_t h) {
  if (!endian) {
    endian = byteorder();
  }
  return endian == __LITTLE_ENDIAN ? byteswap16(h) : h;
}

uint16_t ntoh16(uint16_t n) {
  if (!endian) {
    endian = byteorder();
  }
  return endian == __LITTLE_ENDIAN ? byteswap16(n) : n;
}

uint32_t hton32(uint32_t h) {
  if (!endian) {
    endian = byteorder();
  }
  return endian == __LITTLE_ENDIAN ? byteswap32(h) : h;
}

uint32_t ntoh32(uint32_t n) {
  if (!endian) {
    endian = byteorder();
  }
  return endian == __LITTLE_ENDIAN ? byteswap32(n) : n;
}

/*
 * Checksum
 */

uint16_t cksum16(uint16_t *addr, uint16_t count, uint32_t init) {
  uint32_t sum;

  sum = init;
  while (count > 1) {
    // 以下と同じ動作
    //  sum = sum + *addr;
    //  addr = addr + 1;
    sum += *(addr++);

    //"addr +1"で2バイト進んだので、カウントを２減らす
    count -= 2;
  }

  // １バイトだけ残っていた場合、addr(uint16_t型)  を uint8_t(１バイト)
  // 型のポインタに変換(キャスト)
  if (count > 0) {
    sum += *(uint8_t *)addr;
  }

  // 上位16ビットが0にならない間、上位16ビットと下位16ビットを加算する
  while ((sum >> 16) != 0) {
    sum = (sum & 0xffff) + (sum >> 16);
  }
  // 全ビット反転し、下位16ビットを返す
  return ~(uint16_t)sum;
}
