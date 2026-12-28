/* ----------------------------------------------------------------------------
NeverSight: arenas that are committed as a whole but use small pages only
(`mi_option_arena_eager_commit` is 3), as the kernel sees them. Runs with that
option set in the environment, in any mix of upper and lower case.
-----------------------------------------------------------------------------*/
#include <mimalloc.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x)  do { if (!(x)) { fprintf(stderr, "failed: %s (line %d)\n", #x, __LINE__); return 1; } } while(0)

typedef struct mapping_s {
  unsigned long start, end;
  char perms[8];
  unsigned long huge_kib;
  int  no_huge_pages;
} mapping_t;

// The mapping of this process that holds `p`.
static int find_mapping(const void* p, mapping_t* found) {
  FILE* f = fopen("/proc/self/smaps", "r");
  if (f == NULL) return 0;
  char line[1024];
  int inside = 0, seen = 0;
  while (fgets(line, sizeof(line), f) != NULL) {
    mapping_t m; memset(&m, 0, sizeof(m));
    if (sscanf(line, "%lx-%lx %7s", &m.start, &m.end, m.perms) == 3) {
      inside = ((unsigned long)p >= m.start && (unsigned long)p < m.end);
      if (inside) { *found = m; seen = 1; }
    }
    else if (inside && strncmp(line, "AnonHugePages:", 14) == 0) {
      found->huge_kib = strtoul(line + 14, NULL, 10);
    }
    else if (inside && strncmp(line, "VmFlags:", 8) == 0) {
      found->no_huge_pages = (strstr(line, " nh") != NULL);
    }
  }
  fclose(f);
  return seen;
}

static int has_file(const char* path) {
  FILE* f = fopen(path, "r");
  if (f == NULL) return 0;
  fclose(f);
  return 1;
}

int main(void) {
  CHECK(mi_option_get(mi_option_arena_eager_commit) == 3);
  enum { N = 64, SIZE = 1024*1024 };
  char* blocks[N];
  for (int i = 0; i < N; i++) {
    blocks[i] = (char*)mi_malloc(SIZE);
    CHECK(blocks[i] != NULL);
    memset(blocks[i], i + 1, SIZE);
  }
  mapping_t m;
  CHECK(find_mapping(blocks[N-1], &m));
  CHECK(strncmp(m.perms, "rw", 2) == 0);
  // one mapping for the arena, not one that grew with each allocation
  CHECK(m.end - m.start >= 128ul*SIZE);
  CHECK(m.huge_kib == 0);
  if (has_file("/sys/kernel/mm/transparent_hugepage/enabled")) CHECK(m.no_huge_pages);
  for (int i = 0; i < N; i++) {
    CHECK(blocks[i][0] == i + 1 && blocks[i][SIZE-1] == i + 1);
    mi_free(blocks[i]);
  }
  // memory that went back to the system is there again
  mi_collect(true);
  char* p = (char*)mi_zalloc(8*SIZE);
  CHECK(p != NULL && p[0] == 0 && p[8*SIZE-1] == 0);
  mi_free(p);
  return 0;
}
