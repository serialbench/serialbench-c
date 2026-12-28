#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <chrono>
#include <functional>
#include <string>

extern "C" const char *g_cur_op;
extern "C" int g_check_failed;

#if HAVE_NLOHMANN
#include <nlohmann/json.hpp>
#endif
#if HAVE_RYML
#include <ryml.hpp>
#endif
#if HAVE_SIMDJSON
#include <simdjson.h>
#endif
#if HAVE_PUGIXML
#include <pugixml.hpp>
#endif

static char *read_file_cxx(const char *path, size_t *len) {
  FILE *f = fopen(path, "rb");
  if (!f) return nullptr;
  fseek(f, 0, SEEK_END); *len = (size_t)ftell(f); fseek(f, 0, SEEK_SET);
  char *b = (char *)malloc(*len + 1);
  if (fread(b, 1, *len, f) != *len) { free(b); fclose(f); return nullptr; }
  b[*len] = 0; fclose(f); return b;
}
static double now_cxx() {
  return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

#if HAVE_PUGIXML
/* generation-row contract (README "Generation rows"): the output bytes
   are PRODUCED into a real sink on every adapter. This is pugixml's
   documented serialize-to-string pattern — an xml_writer appending to
   a std::string that is freshly allocated per iteration, the same shape
   as leptris_document_serialize + leptris_free_string and
   xmlDocDumpMemory + xmlFree on the C legs. The previous counting
   no-op writer ({ n += size; }) never allocated or copied a byte, so
   the pugixml generation row was not like-for-like with the legs that
   materialize the output. */
struct pugi_string_writer : pugi::xml_writer {
  std::string out;
  void write(const void *data, size_t size) override {
    out.append(static_cast<const char *>(data), size);
  }
};
#endif

extern "C" void bench_cpp(const char *dir, const char *want, void (*emit)(const char *, const char *, const char *, int, double)) {
  (void)want;
  static const char *sizes[] = {"small", "medium", "large"};
  static const int iters[] = {10, 3, 1};
  char path[600];

#if HAVE_NLOHMANN
  if (!want || !strcmp(want, "json"))
  for (int s = 0; s < 3; s++) {
    snprintf(path, sizeof path, "%s/%s.json", dir, sizes[s]);
    size_t len; char *data = read_file_cxx(path, &len);
    if (!data) continue;
    for (int i = 0; i < 3; i++) { auto j = nlohmann::json::parse(data, data + len); (void)j; }
    double t0 = now_cxx();
    for (int i = 0; i < iters[s]; i++) { auto j = nlohmann::json::parse(data, data + len); (void)j; }
    emit("nlohmann-json", "json", sizes[s], iters[s], now_cxx() - t0);

    g_cur_op = "generation";
    for (int i = 0; i < 3; i++) { auto j = nlohmann::json::parse(data, data + len); auto s2 = j.dump(); }
    t0 = now_cxx();
    for (int i = 0; i < iters[s]; i++) { auto j = nlohmann::json::parse(data, data + len); auto s2 = j.dump(); }
    emit("nlohmann-json", "json", sizes[s], iters[s], now_cxx() - t0);
    g_cur_op = "parsing";
    free(data);
  }
#endif

#if HAVE_RYML
  if (!want || !strcmp(want, "yaml"))
  for (int s = 0; s < 3; s++) {
    snprintf(path, sizeof path, "%s/%s.yaml", dir, sizes[s]);
    size_t len; char *data = read_file_cxx(path, &len);
    if (!data) continue;
    char *buf = (char *)malloc(len + 1);
    for (int i = 0; i < 3; i++) {
      memcpy(buf, data, len + 1);
      ryml::Tree tree = ryml::parse_in_place(ryml::substr(buf, len));
      (void)tree;
    }
    double t0 = now_cxx();
    for (int i = 0; i < iters[s]; i++) {
      memcpy(buf, data, len + 1);
      ryml::Tree tree = ryml::parse_in_place(ryml::substr(buf, len));
      (void)tree;
    }
    emit("rapidyaml", "yaml", sizes[s], iters[s], now_cxx() - t0);

    g_cur_op = "generation";
    for (int i = 0; i < 3; i++) {
      memcpy(buf, data, len + 1);
      ryml::Tree tree = ryml::parse_in_place(ryml::substr(buf, len));
      size_t cap = len * 4;
      char *ebuf = (char *)malloc(cap);
      ryml::emit_yaml(tree, ryml::substr(ebuf, cap));
      free(ebuf);
    }
    t0 = now_cxx();
    for (int i = 0; i < iters[s]; i++) {
      memcpy(buf, data, len + 1);
      ryml::Tree tree = ryml::parse_in_place(ryml::substr(buf, len));
      size_t cap = len * 4;
      char *ebuf = (char *)malloc(cap);
      ryml::emit_yaml(tree, ryml::substr(ebuf, cap));
      free(ebuf);
    }
    emit("rapidyaml", "yaml", sizes[s], iters[s], now_cxx() - t0);
    g_cur_op = "parsing";
    free(buf); free(data);
  }
#endif

#if HAVE_SIMDJSON
  if (!want || !strcmp(want, "json"))
  for (int s = 0; s < 3; s++) {
    snprintf(path, sizeof path, "%s/%s.json", dir, sizes[s]);
    size_t len; char *data = read_file_cxx(path, &len);
    if (!data) continue;
    simdjson::dom::parser parser;
    simdjson::padded_string pdoc(data, len);
    for (int i = 0; i < 3; i++) { auto e = parser.parse(pdoc).value(); (void)e; }
    double t0 = now_cxx();
    for (int i = 0; i < iters[s]; i++) { auto e = parser.parse(pdoc).value(); (void)e; }
    emit("simdjson", "json", sizes[s], iters[s], now_cxx() - t0);
    free(data);
  }
#endif

#if HAVE_PUGIXML
  if (!want || !strcmp(want, "xml"))
  for (int s = 0; s < 3; s++) {
    snprintf(path, sizeof path, "%s/%s.xml", dir, sizes[s]);
    size_t len; char *data = read_file_cxx(path, &len);
    if (!data) continue;
    /* parse_ws_pcdata: pugixml's default drops whitespace-only text
       nodes, which would shrink the DOM ~1.8x vs DOM-compliant
       parsers (leptris, libxml2) on indented fixtures and skew the
       comparison; see leptris#1842 */
    const unsigned pugi_opts = pugi::parse_default | pugi::parse_ws_pcdata;
    for (int i = 0; i < 3; i++) { pugi::xml_document doc; doc.load_buffer(data, len, pugi_opts); }
    double t0 = now_cxx();
    for (int i = 0; i < iters[s]; i++) { pugi::xml_document doc; doc.load_buffer(data, len, pugi_opts); }
    emit("pugixml", "xml", sizes[s], iters[s], now_cxx() - t0);

    g_cur_op = "generation";
    /* the sink is constructed inside the loop: a fresh string per
       iteration (alloc + free), matching the C legs' per-iteration
       leptris_document_serialize/xmlDocDumpMemory allocations */
    size_t gen_bytes = 0;
    for (int i = 0; i < 3; i++) {
      pugi::xml_document doc; doc.load_buffer(data, len, pugi_opts);
      pugi_string_writer w; doc.print(w);
      gen_bytes += w.out.size();
    }
    t0 = now_cxx();
    for (int i = 0; i < iters[s]; i++) {
      pugi::xml_document doc; doc.load_buffer(data, len, pugi_opts);
      pugi_string_writer w;
      doc.print(w);
      gen_bytes += w.out.size();
    }
    emit("pugixml", "xml", sizes[s], iters[s], now_cxx() - t0);
    /* a generation row that produced no bytes is a harness defect, not
       a fast serializer */
    if (gen_bytes == 0) g_check_failed = 1;

    g_cur_op = "xpath";
    static const char *qs[] = {"//user | //record", "//user[@id='101']", "//preferences/theme"};
    for (int i = 0; i < 3; i++) { pugi::xml_document doc; doc.load_buffer(data, len, pugi_opts); for (const char *q : qs) doc.select_nodes(q); }
    t0 = now_cxx();
    for (int i = 0; i < iters[s]; i++) {
      pugi::xml_document doc; doc.load_buffer(data, len, pugi_opts);
      for (const char *q : qs) doc.select_nodes(q);
    }
    emit("pugixml", "xml", sizes[s], iters[s], now_cxx() - t0);
    g_cur_op = "parsing";
    free(data);
  }
#endif
}

extern "C" void bench_cpp_check(const char *dir) {
  static const char *sizes[] = {"small", "medium", "large"};
  char path[600];
#if HAVE_PUGIXML
  for (int s = 0; s < 3; s++) {
    snprintf(path, sizeof path, "%s/%s.xml", dir, sizes[s]);
    size_t len; char *data = read_file_cxx(path, &len);
    if (!data) continue;
    pugi::xml_document doc;
    pugi::xml_parse_result r = doc.load_buffer(data, len, pugi::parse_default | pugi::parse_ws_pcdata);
    long n = r ? (long)doc.select_nodes("//*").size() : -1;
    printf("CHECK xml pugixml %s count=%ld %s\n", sizes[s], n, r && n > 0 ? "OK" : "FAIL");
    if (!r || n <= 0) g_check_failed = 1;
    /* generation-row contract: the serialize sink must receive non-empty
       bytes that re-parse to the same element count. GENCHECK is not a
       CHECK line, so the cross-adapter count gate ignores it; a failure
       still trips the "CHECK FAILED" summary. */
    {
      pugi_string_writer w;
      doc.print(w);
      long reread = -1;
      if (!w.out.empty()) {
        pugi::xml_document copy;
        if (copy.load_buffer(w.out.data(), w.out.size(), pugi::parse_default | pugi::parse_ws_pcdata))
          reread = (long)copy.select_nodes("//*").size();
      }
      int ok = !w.out.empty() && reread == n;
      printf("GENCHECK xml pugixml %s bytes=%ld %s\n", sizes[s], (long)w.out.size(), ok ? "OK" : "FAIL");
      if (!ok) g_check_failed = 1;
    }
    free(data);
  }
#endif
#if HAVE_NLOHMANN
  for (int s = 0; s < 3; s++) {
    snprintf(path, sizeof path, "%s/%s.json", dir, sizes[s]);
    size_t len; char *data = read_file_cxx(path, &len);
    if (!data) continue;
    try {
      auto j = nlohmann::json::parse(data, data + len);
      std::function<long(const nlohmann::json&)> count = [&](const nlohmann::json &v) -> long {
        if (v.is_object() || v.is_array()) {
          long n = 1;
          for (auto it = v.begin(); it != v.end(); ++it) n += count(*it);
          return n;
        }
        return 1;
      };
      printf("CHECK json nlohmann-json %s count=%ld OK\n", sizes[s], count(j));
    } catch (...) {
      printf("CHECK json nlohmann-json %s FAIL\n", sizes[s]);
      g_check_failed = 1;
    }
    free(data);
  }
#endif
#if HAVE_SIMDJSON
  for (int s = 0; s < 3; s++) {
    snprintf(path, sizeof path, "%s/%s.json", dir, sizes[s]);
    size_t len; char *data = read_file_cxx(path, &len);
    if (!data) continue;
    simdjson::dom::parser parser;
    simdjson::padded_string pdoc(data, len);
    auto er = parser.parse(pdoc);
    if (er.error() == simdjson::SUCCESS) {
      printf("CHECK json simdjson %s count=-1 OK\n", sizes[s]);
    } else {
      printf("CHECK json simdjson %s FAIL\n", sizes[s]);
      g_check_failed = 1;
    }
    free(data);
  }
#endif
}

extern "C" void bench_cpp_serializers(void (*ser)(const char *, const char *, const char *)) {
#if HAVE_SIMDJSON
  ser("simdjson", "json", SIMDJSON_VERSION);
#endif
#if HAVE_PUGIXML
  char v[16];
  snprintf(v, sizeof v, "%d.%d", PUGIXML_VERSION / 1000, PUGIXML_VERSION % 1000 / 10);
  ser("pugixml", "xml", v);
#endif
}
