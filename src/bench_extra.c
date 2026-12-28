/* json-c lives here: its typedef json_object collides with jansson's
 * json_object() function, so the two cannot share a TU. */
/* issue #14: every row is the minimum of BENCH_REPS timed passes */
#define BENCH_REPS 5
#if HAVE_JSON_C
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <json-c/json.h>

static char *read_file_x(const char *path, size_t *len) {
  FILE *f = fopen(path, "rb");
  if (!f) return NULL;
  fseek(f, 0, SEEK_END); *len = (size_t)ftell(f); fseek(f, 0, SEEK_SET);
  char *b = malloc(*len + 1);
  if (fread(b, 1, *len, f) != *len) { free(b); fclose(f); return NULL; }
  b[*len] = 0; fclose(f); return b;
}
/* issue #14: process CPU time, not wall clock */
static double now_x(void) { struct timespec ts; clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts); return ts.tv_sec + ts.tv_nsec / 1e9; }

void bench_jsonc(const char *dir, const char *want, void (*emit)(const char *, const char *, const char *, int, double)) {
  if (want && strcmp(want, "json")) return;
  static const char *sizes[] = {"small", "medium", "large"};
  /* issue #14: 1000 iterations for the sub-microsecond small fixtures */
  static const int iters[] = {1000, 3, 1};
  char path[512];
  for (int s = 0; s < 3; s++) {
    snprintf(path, sizeof path, "%s/%s.json", dir, sizes[s]);
    size_t len; char *data = read_file_x(path, &len);
    if (!data) continue;
    for (int i = 0; i < 3; i++) { struct json_object *o = json_tokener_parse(data); if (o) json_object_put(o); }
    double best = 1e300;
    for (int r = 0; r < BENCH_REPS; r++) {
      double t0 = now_x();
      for (int i = 0; i < iters[s]; i++) { struct json_object *o = json_tokener_parse(data); if (o) json_object_put(o); }
      double el = now_x() - t0;
      if (el < best) best = el;
    }
    emit("json-c", "json", sizes[s], iters[s], best);
    free(data);
  }
}

extern const char *g_cur_op;
extern int g_check_failed;

void bench_jsonc_generation(const char *dir, const char *want, void (*emit)(const char *, const char *, const char *, int, double)) {
  if (want && strcmp(want, "json")) return;
  static const char *sizes[] = {"small", "medium", "large"};
  static const int iters[] = {1000, 3, 1};
  char path[512];
  for (int s = 0; s < 3; s++) {
    snprintf(path, sizeof path, "%s/%s.json", dir, sizes[s]);
    size_t len; char *data = read_file_x(path, &len);
    if (!data) continue;
    for (int i = 0; i < 3; i++) {
      struct json_object *o = json_tokener_parse(data);
      if (o) { const char *out = json_object_to_json_string_ext(o, JSON_C_TO_STRING_PLAIN); (void)out; json_object_put(o); }
    }
    double best = 1e300;
    for (int r = 0; r < BENCH_REPS; r++) {
      double t0 = now_x();
      for (int i = 0; i < iters[s]; i++) {
        struct json_object *o = json_tokener_parse(data);
        if (o) { const char *out = json_object_to_json_string_ext(o, JSON_C_TO_STRING_PLAIN); (void)out; json_object_put(o); }
      }
      double el = now_x() - t0;
      if (el < best) best = el;
    }
    g_cur_op = "generation";
    emit("json-c", "json", sizes[s], iters[s], best);
    g_cur_op = "parsing";
    free(data);
  }
}

void bench_jsonc_check(const char *dir) {
  static const char *sizes[] = {"small", "medium", "large"};
  char path[512];
  for (int s = 0; s < 3; s++) {
    snprintf(path, sizeof path, "%s/%s.json", dir, sizes[s]);
    size_t len; char *data = read_file_x(path, &len);
    if (!data) continue;
    struct json_object *o = json_tokener_parse(data);
    int ok = o != NULL;
    printf("CHECK json json-c %s count=-1 %s\n", sizes[s], ok ? "OK" : "FAIL");
    if (!ok) g_check_failed = 1;
    if (o) json_object_put(o);
    free(data);
  }
}
#else
#include <stddef.h>
void bench_jsonc(const char *dir, const char *want, void (*emit)(const char *, const char *, const char *, int, double)) {
  if (want && strcmp(want, "json")) return; (void)dir; (void)emit; }
void bench_jsonc_generation(const char *dir, const char *want, void (*emit)(const char *, const char *, const char *, int, double)) {
  if (want && strcmp(want, "json")) return; (void)dir; (void)emit; }
void bench_jsonc_check(const char *dir) { (void)dir; }
#endif

#if HAVE_TINYCBOR
/* tinycbor lives in its own TU: its cbor.h collides with libcbor's. The
 * exact path arrives via TINYCBOR_CBOR_H so no -I ordering games. */
#include TINYCBOR_CBOR_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static char *read_file_tc(const char *path, size_t *len) {
  FILE *f = fopen(path, "rb");
  if (!f) return NULL;
  fseek(f, 0, SEEK_END); *len = (size_t)ftell(f); fseek(f, 0, SEEK_SET);
  char *b = malloc(*len + 1);
  if (fread(b, 1, *len, f) != *len) { free(b); fclose(f); return NULL; }
  b[*len] = 0; fclose(f); return b;
}
static double now_tc(void) { struct timespec ts; clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts); return ts.tv_sec + ts.tv_nsec / 1e9; }

static void walk_tinycbor(CborValue *it) {
  while (!cbor_value_at_end(it)) {
    if (cbor_value_is_container(it)) {
      CborValue rec;
      cbor_value_enter_container(it, &rec);
      walk_tinycbor(&rec);
      cbor_value_leave_container(it, &rec);
    } else {
      cbor_value_advance(it);
    }
  }
}

static long walk_count_tinycbor(CborValue *it) {
  long n = 0;
  while (!cbor_value_at_end(it)) {
    n++;
    if (cbor_value_is_container(it)) {
      CborValue rec;
      cbor_value_enter_container(it, &rec);
      n += walk_count_tinycbor(&rec);
      cbor_value_leave_container(it, &rec);
    } else {
      cbor_value_advance(it);
    }
  }
  return n;
}

extern int g_check_failed;

void bench_tinycbor_check(const char *dir) {
  static const char *sizes[] = {"small", "medium", "large"};
  char path[512];
  for (int s = 0; s < 3; s++) {
    snprintf(path, sizeof path, "%s/%s.cbor", dir, sizes[s]);
    size_t len; char *data = read_file_tc(path, &len);
    if (!data) continue;
    CborParser parser; CborValue it;
    long n = -1;
    int ok = cbor_parser_init((const uint8_t *)data, len, 0, &parser, &it) == CborNoError;
    if (ok) n = walk_count_tinycbor(&it);
    printf("CHECK cbor tinycbor %s count=%ld %s\n", sizes[s], n, ok && n > 0 ? "OK" : "FAIL");
    if (!ok || n <= 0) g_check_failed = 1;
    free(data);
  }
}

void bench_tinycbor(const char *dir, const char *want, void (*emit)(const char *, const char *, const char *, int, double)) {
  if (want && strcmp(want, "cbor")) return;
  static const char *sizes[] = {"small", "medium", "large"};
  static const int iters[] = {1000, 3, 1};
  char path[512];
  for (int s = 0; s < 3; s++) {
    snprintf(path, sizeof path, "%s/%s.cbor", dir, sizes[s]);
    size_t len; char *data = read_file_tc(path, &len);
    if (!data) continue;
    for (int i = 0; i < 3; i++) {
      CborParser parser; CborValue it;
      if (cbor_parser_init((const uint8_t *)data, len, 0, &parser, &it) == CborNoError) walk_tinycbor(&it);
    }
    double best = 1e300;
    for (int r = 0; r < BENCH_REPS; r++) {
      double t0 = now_tc();
      for (int i = 0; i < iters[s]; i++) {
        CborParser parser; CborValue it;
        if (cbor_parser_init((const uint8_t *)data, len, 0, &parser, &it) == CborNoError) walk_tinycbor(&it);
      }
      double el = now_tc() - t0;
      if (el < best) best = el;
    }
    emit("tinycbor", "cbor", sizes[s], iters[s], best);
    free(data);
  }
}
#else
#include <string.h>
static long walk_count_tinycbor(CborValue *it) {
  long n = 0;
  while (!cbor_value_at_end(it)) {
    n++;
    if (cbor_value_is_container(it)) {
      CborValue rec;
      cbor_value_enter_container(it, &rec);
      n += walk_count_tinycbor(&rec);
      cbor_value_leave_container(it, &rec);
    } else {
      cbor_value_advance(it);
    }
  }
  return n;
}

extern int g_check_failed;

void bench_tinycbor_check(const char *dir) {
  static const char *sizes[] = {"small", "medium", "large"};
  char path[512];
  for (int s = 0; s < 3; s++) {
    snprintf(path, sizeof path, "%s/%s.cbor", dir, sizes[s]);
    size_t len; char *data = read_file_tc(path, &len);
    if (!data) continue;
    CborParser parser; CborValue it;
    long n = -1;
    int ok = cbor_parser_init((const uint8_t *)data, len, 0, &parser, &it) == CborNoError;
    if (ok) n = walk_count_tinycbor(&it);
    printf("CHECK cbor tinycbor %s count=%ld %s\n", sizes[s], n, ok && n > 0 ? "OK" : "FAIL");
    if (!ok || n <= 0) g_check_failed = 1;
    free(data);
  }
}

void bench_tinycbor(const char *dir, const char *want, void (*emit)(const char *, const char *, const char *, int, double)) {
  if (want && strcmp(want, "cbor")) return; (void)dir; (void)emit; }
#endif

extern void bench_cpp(const char *dir, const char *want, void (*emit)(const char *, const char *, const char *, int, double));
extern void bench_cpp_serializers(void (*ser)(const char *, const char *, const char *));

void bench_extra(const char *dir, const char *want, void (*emit)(const char *, const char *, const char *, int, double),
                 void (*ser)(const char *, const char *, const char *)) {
  bench_jsonc(dir, want, emit);
  bench_jsonc_generation(dir, want, emit);
  bench_tinycbor(dir, want, emit);
  bench_cpp(dir, want, emit);
  bench_cpp_serializers(ser);
  int json_ok = !want || !strcmp(want, "json");
  int yaml_ok = !want || !strcmp(want, "yaml");
  int cbor_ok = !want || !strcmp(want, "cbor");
#if HAVE_JSON_C
  if (json_ok) ser("json-c", "json", json_c_version());
#endif
#if HAVE_NLOHMANN
  if (json_ok) ser("nlohmann-json", "json", "3.x");
#endif
#if HAVE_RYML
  if (yaml_ok) ser("rapidyaml", "yaml", "0.7");
#endif
#if HAVE_TINYCBOR
  if (cbor_ok) ser("tinycbor", "cbor", "0.6");
#endif
}
