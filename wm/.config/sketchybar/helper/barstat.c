// Compiled replacement for the polling plugins (cpu.sh, wifi.sh, clock.sh).
// Usage: barstat cpu|wifi|clock   ($NAME is the sketchybar item, as in scripts)
//
// Reads kernel counters directly instead of spawning ps/netstat/awk, then
// execs `sketchybar` to update the item. Rates are averages since the previous
// run; the previous counters are kept in $TMPDIR. Built by build.sh.

#include <mach/mach.h>
#include <net/if.h>
#include <net/route.h>
#include <netinet/in.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/sysctl.h>
#include <time.h>
#include <unistd.h>

typedef struct {
  double when;
  uint64_t a, b, id;
} State;

static double now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec + t.tv_nsec / 1e9;
}

// Stores cur and returns true if a usable previous state existed.
static bool swap_state(const char *key, const State *cur, State *prev) {
  char path[1024], tmp[1080];
  const char *dir = getenv("TMPDIR");
  snprintf(path, sizeof path, "%s/barstat_%s", dir ? dir : "/tmp", key);
  snprintf(tmp, sizeof tmp, "%s.%d", path, getpid());
  bool ok = false;
  FILE *f = fopen(path, "rb");
  if (f) {
    ok = fread(prev, sizeof *prev, 1, f) == 1;
    fclose(f);
  }
  if ((f = fopen(tmp, "wb"))) {
    bool wrote = fwrite(cur, sizeof *cur, 1, f) == 1;
    if (fclose(f) == 0 && wrote) rename(tmp, path);
    else unlink(tmp);
  }
  // Counters going backwards means a reboot or an interface reset.
  return ok && prev->id == cur->id && prev->when < cur->when &&
         prev->a <= cur->a && prev->b <= cur->b;
}

static int update(char *const argv[]) {
  execvp("sketchybar", argv);
  perror("barstat: sketchybar");
  return 1;
}

static bool cpu_ticks(uint64_t *busy, uint64_t *total) {
  host_cpu_load_info_data_t c;
  mach_msg_type_number_t n = HOST_CPU_LOAD_INFO_COUNT;
  if (host_statistics(mach_host_self(), HOST_CPU_LOAD_INFO,
                      (host_info_t)&c, &n) != KERN_SUCCESS)
    return false;
  *busy = (uint64_t)c.cpu_ticks[CPU_STATE_USER] +
          c.cpu_ticks[CPU_STATE_SYSTEM] + c.cpu_ticks[CPU_STATE_NICE];
  *total = *busy + c.cpu_ticks[CPU_STATE_IDLE];
  return true;
}

static int cpu(void) {
  State cur = {0}, prev;
  if (!cpu_ticks(&cur.a, &cur.b)) return 1;
  cur.when = now();
  if (!swap_state("cpu", &cur, &prev) || cur.b - prev.b < 50) {
    // First run, or run again immediately: take a short sample instead.
    prev = cur;
    usleep(150000);
    if (!cpu_ticks(&cur.a, &cur.b)) return 1;
  }
  double load = cur.b > prev.b && cur.a >= prev.a
                    ? (double)(cur.a - prev.a) / (cur.b - prev.b) : 0;
  if (load > 1) load = 1;

  // Memory in use: active + wired + compressed, as a share of physical RAM.
  vm_statistics64_data_t vm;
  mach_msg_type_number_t n = HOST_VM_INFO64_COUNT;
  uint64_t ram = 0;
  size_t len = sizeof ram;
  if (host_statistics64(mach_host_self(), HOST_VM_INFO64, (host_info64_t)&vm,
                        &n) != KERN_SUCCESS ||
      sysctlbyname("hw.memsize", &ram, &len, NULL, 0) || !ram)
    return 1;
  double used = ((double)vm.active_count + vm.wire_count +
                 vm.compressor_page_count) * vm_kernel_page_size;

  char label[64], graph[16];
  snprintf(label, sizeof label, "label=%d%%  \U000F035B %d%%",
           (int)(load * 100), (int)(used * 100 / ram));
  snprintf(graph, sizeof graph, "%.2f", load);
  return update((char *[]){"sketchybar", "--set", "cpu", label, "--push",
                           "cpu_graph", graph, NULL});
}

static char *net_sysctl(int family, int op, int arg, size_t *len) {
  int mib[6] = {CTL_NET, PF_ROUTE, 0, family, op, arg};
  for (int tries = 0; tries < 4; tries++) {
    if (sysctl(mib, 6, NULL, len, NULL, 0)) return NULL;
    *len += *len / 4 + 1024;
    char *buf = malloc(*len);
    if (!buf) return NULL;
    if (!sysctl(mib, 6, buf, len, NULL, 0)) return buf;
    free(buf); // the table grew in between; retry
  }
  return NULL;
}

// Interface index of the primary IPv4 default route, or 0 when offline.
static int default_interface(void) {
  size_t len;
  int index = 0;
  char *buf = net_sysctl(AF_INET, NET_RT_DUMP, 0, &len);
  if (!buf) return 0;
  for (char *p = buf; p + sizeof(struct rt_msghdr) <= buf + len;) {
    struct rt_msghdr *r = (struct rt_msghdr *)p;
    if (!r->rtm_msglen) break;
    struct sockaddr_in *dst = (struct sockaddr_in *)(r + 1);
    if ((r->rtm_flags & RTF_UP) &&
        !(r->rtm_flags & (RTF_IFSCOPE | RTF_HOST)) &&
        (r->rtm_addrs & RTA_DST) && dst->sin_addr.s_addr == INADDR_ANY) {
      index = r->rtm_index;
      break;
    }
    p += r->rtm_msglen;
  }
  free(buf);
  return index;
}

static bool interface_bytes(int index, uint64_t *rx, uint64_t *tx) {
  size_t len;
  bool found = false;
  char *buf = net_sysctl(0, NET_RT_IFLIST2, index, &len);
  if (!buf) return false;
  for (char *p = buf; p + sizeof(struct if_msghdr) <= buf + len;) {
    struct if_msghdr *h = (struct if_msghdr *)p;
    if (!h->ifm_msglen) break;
    if (h->ifm_type == RTM_IFINFO2 && h->ifm_index == index) {
      struct if_msghdr2 *m = (struct if_msghdr2 *)p;
      *rx = m->ifm_data.ifi_ibytes;
      *tx = m->ifm_data.ifi_obytes;
      found = true;
      break;
    }
    p += h->ifm_msglen;
  }
  free(buf);
  return found;
}

static void human(char *out, size_t n, double b) {
  if (b < 1024) snprintf(out, n, "%4dB", (int)b);
  else if (b < 1048576) snprintf(out, n, "%4.0fK", b / 1024);
  else if (b < 1073741824) snprintf(out, n, "%4.1fM", b / 1048576);
  else snprintf(out, n, "%4.1fG", b / 1073741824);
}

static int wifi(char *item) {
  State cur = {0}, prev;
  char label[96] = "label=offline", down[24], up[24];
  int index = default_interface();
  if (index && interface_bytes(index, &cur.a, &cur.b)) {
    cur.id = index;
    cur.when = now();
    if (!swap_state("net", &cur, &prev)) prev = cur;
    double dt = cur.when - prev.when;
    if (dt < 1) dt = 1;
    human(down, sizeof down, (cur.a - prev.a) / dt);
    human(up, sizeof up, (cur.b - prev.b) / dt);
    snprintf(label, sizeof label, "label=\U000F01DA%s \U000F0552%s", down, up);
  }
  return update((char *[]){"sketchybar", "--set", item, label, NULL});
}

static int clock_item(char *item) {
  char icon[32], label[32];
  time_t t = time(NULL);
  struct tm *tm = localtime(&t);
  strftime(icon, sizeof icon, "icon=%a %-d", tm);
  strftime(label, sizeof label, "label=%H:%M", tm);
  return update((char *[]){"sketchybar", "--set", item, icon, label, NULL});
}

int main(int argc, char **argv) {
  char *item = getenv("NAME");
  if (argc == 2 && !strcmp(argv[1], "cpu")) return cpu();
  if (argc == 2 && item && !strcmp(argv[1], "wifi")) return wifi(item);
  if (argc == 2 && item && !strcmp(argv[1], "clock")) return clock_item(item);
  fprintf(stderr, "usage: NAME=<item> barstat cpu|wifi|clock\n");
  return 2;
}
