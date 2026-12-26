#pragma once
typedef int esp_err_t, esp_partition_type_t, esp_partition_subtype_t, esp_partition_mmap_handle_t;
const int ESP_OK = 0, ESP_PARTITION_MMAP_DATA = 0;
struct esp_partition_t { std::vector<uint8_t> b; };
extern esp_partition_t flashParts[9];                // by subtype
inline const esp_partition_t *esp_partition_find_first(int, int sub, void *) { return &flashParts[sub]; }
inline uint8_t *place(const esp_partition_t *p, uint32_t at, uint32_t n) { if (at + n > p->b.size()) { puts("FAIL: outside the partition"); exit(1); } return (uint8_t *)&p->b[at]; }
inline int esp_partition_read(const esp_partition_t *p, uint32_t at, void *to, uint32_t n) { memcpy(to, place(p, at, n), n); return ESP_OK; }
inline int esp_partition_erase_range(const esp_partition_t *p, uint32_t at, uint32_t n) {
  uint8_t *d = place(p, at, n); bool cut = lastStep();
  memset(d, 0xFF, cut ? n / 2 : n); if (cut) throw PowerCut();
  return ESP_OK;
}
inline int esp_partition_write(const esp_partition_t *p, uint32_t at, const void *from, uint32_t n) {
  uint8_t *d = place(p, at, n); bool cut = lastStep();
  for (uint32_t i = 0; i < (cut ? n / 2 : n); i++) d[i] &= ((const uint8_t *)from)[i];      // flash only turns 1 into 0
  if (cut) throw PowerCut();
  return ESP_OK;
}
inline int esp_partition_mmap(const esp_partition_t *, int, uint32_t, int, const void **, int *) { return -1; }
inline void esp_partition_munmap(int) {}
