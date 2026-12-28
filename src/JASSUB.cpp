#include "../lib/libass/libass/ass.h"
#include <cstdint>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>

#include <emscripten/bind.h>
#include <emscripten/em_js.h>
#include <iconv.h>

// Replaces the musl iconv, which adds 133 KB of tables and can not encode GBK, Big5 or Korean.
// libass needs it for old CJK fonts without a Unicode cmap.

// TextDecoder can not encode, so decode every code and invert the result.
// One large decode is 5 times faster than one per code.
EM_JS(void, fillCodePage, (uint16_t *table, int codePage), {
  const forEachCode = visit => {
    for (let code = 0x20; code <= 0xFF; code++) visit(code);
    for (let lead = 0x81; lead <= 0xFE; lead++) {
      // duplicate Shift-JIS rows
      if (codePage == 932 && (lead == 0xED || lead == 0xEE)) continue;
      for (let trail = 0x40; trail <= 0xFE; trail++) visit(lead << 8 | trail);
    }
  };

  const lines = new Uint8Array(0x12000);
  let size = 0;
  forEachCode(code => {
    if (code > 0xFF) lines[size++] = code >> 8;
    lines[size++] = code;
    lines[size++] = 10;
  });

  const decoder = new TextDecoder(({ 932: "shift_jis", 936: "gbk", 949: "euc-kr", 950: "big5" })[codePage]);
  const text = decoder.decode(lines.subarray(0, size));
  const result = HEAPU16.subarray(table >>> 1, (table >>> 1) + 0x10000);
  let position = 0;
  forEachCode(code => {
    const character = text.charCodeAt(position++);
    if (text.charCodeAt(position++) == 10) {
      if (character != 0xFFFD && !result[character]) result[character] = code;
    } else {
      // invalid codes can decode to more than one character
      while (text.charCodeAt(position++) != 10);
    }
  });
});

template <int codePage> static iconv_t codePageTable() {
  static uint16_t *const table = [] {
    uint16_t *memory = (uint16_t *)calloc(0x10000, sizeof(uint16_t));
    if (memory) fillCodePage(memory, codePage);
    return memory;
  }();
  return table ? table : (iconv_t)-1;
}

extern "C" iconv_t iconv_open(const char *to, const char *from) {
  if (!strcmp(to, "CP932")) return codePageTable<932>();
  if (!strcmp(to, "CP936")) return codePageTable<936>();
  if (!strcmp(to, "CP949")) return codePageTable<949>();
  if (!strcmp(to, "CP950")) return codePageTable<950>();
  return (iconv_t)-1;
}

// libass converts one UTF-32LE character at a time
extern "C" size_t iconv(iconv_t table, char **in, size_t *inLeft, char **out, size_t *outLeft) {
  uint32_t character;
  memcpy(&character, *in, sizeof(character));
  uint16_t code = character <= 0xFFFF ? ((uint16_t *)table)[character] : 0;
  if (!code) return (size_t)-1;
  if (code > 0xFF) { *(*out)++ = code >> 8; --*outLeft; }
  *(*out)++ = code; --*outLeft;
  *in += sizeof(character); *inLeft -= sizeof(character);
  return 0;
}

// libass calls this after every character, so keep the table
extern "C" int iconv_close(iconv_t) { return 0; }

int log_level = 3;

void msg_callback(int level, const char *fmt, va_list va, void *data) {
  if (level > log_level) // 6 for verbose
    return;

  const int ERR_LEVEL = 1;
  FILE *stream = level <= ERR_LEVEL ? stderr : stdout;

  fprintf(stream, "JASSUB: ");
  vfprintf(stream, fmt, va);
  fprintf(stream, "\n");
}

static char *copyString(emscripten::val v) {
  return (char*)EM_ASM_PTR({
    return stringToNewUTF8(Emval.toValue($0));
  }, v.as_handle());
}

static void applyStyleStringFields(ASS_Style &style, emscripten::val obj) {
  auto read = [&](const char *key) { return obj[key]; };
  auto v = read("Name");
  if (!v.isUndefined()) { free(style.Name); style.Name = copyString(v); }
  v = read("FontName");
  if (!v.isUndefined()) { free(style.FontName); style.FontName = copyString(v); }
}

static void applyStyleCommonFields(ASS_Style &style, emscripten::val obj) {
  auto read = [&](const char *key) { return obj[key]; };
  auto v = read("FontSize");                   if (!v.isUndefined()) style.FontSize = v.as<double>();
  v = read("PrimaryColour");                    if (!v.isUndefined()) style.PrimaryColour = v.as<uint32_t>();
  v = read("SecondaryColour");                  if (!v.isUndefined()) style.SecondaryColour = v.as<uint32_t>();
  v = read("OutlineColour");                    if (!v.isUndefined()) style.OutlineColour = v.as<uint32_t>();
  v = read("BackColour");                       if (!v.isUndefined()) style.BackColour = v.as<uint32_t>();
  v = read("Bold");                             if (!v.isUndefined()) style.Bold = v.as<int>();
  v = read("Italic");                           if (!v.isUndefined()) style.Italic = v.as<int>();
  v = read("Underline");                        if (!v.isUndefined()) style.Underline = v.as<int>();
  v = read("StrikeOut");                        if (!v.isUndefined()) style.StrikeOut = v.as<int>();
  v = read("ScaleX");                           if (!v.isUndefined()) style.ScaleX = v.as<double>();
  v = read("ScaleY");                           if (!v.isUndefined()) style.ScaleY = v.as<double>();
  v = read("Spacing");                          if (!v.isUndefined()) style.Spacing = v.as<double>();
  v = read("Angle");                            if (!v.isUndefined()) style.Angle = v.as<double>();
  v = read("BorderStyle");                      if (!v.isUndefined()) style.BorderStyle = v.as<int>();
  v = read("Outline");                          if (!v.isUndefined()) style.Outline = v.as<double>();
  v = read("Shadow");                           if (!v.isUndefined()) style.Shadow = v.as<double>();
  v = read("Alignment");                        if (!v.isUndefined()) style.Alignment = v.as<int>();
  v = read("MarginL");                          if (!v.isUndefined()) style.MarginL = v.as<int>();
  v = read("MarginR");                          if (!v.isUndefined()) style.MarginR = v.as<int>();
  v = read("MarginV");                          if (!v.isUndefined()) style.MarginV = v.as<int>();
  v = read("Encoding");                         if (!v.isUndefined()) style.Encoding = v.as<int>();
  v = read("treat_fontname_as_pattern");        if (!v.isUndefined()) style.treat_fontname_as_pattern = v.as<int>();
  v = read("Blur");                             if (!v.isUndefined()) style.Blur = v.as<double>();
  v = read("Justify");                          if (!v.isUndefined()) style.Justify = v.as<int>();
}

class JASSUB {
private:
  ASS_Library *ass_library;
  ASS_Renderer *ass_renderer;

  int canvas_w;
  int canvas_h;

  char *defaultFont;

  std::vector<int32_t> frameImages;

public:
  ASS_Track *track;

  int trackColorSpace;
  JASSUB(int canvas_w, int canvas_h, emscripten::val df) {
    ass_library = NULL;
    ass_renderer = NULL;
    track = NULL;
    this->canvas_w = canvas_w;
    this->canvas_h = canvas_h;

    defaultFont = copyString(df);
    ass_library = ass_library_init();
    if (!ass_library) {
      fprintf(stderr, "JASSUB: ass_library_init failed!\n");
      exit(2);
    }

    ass_set_message_cb(ass_library, msg_callback, NULL);

    ass_renderer = ass_renderer_init(ass_library);
    if (!ass_renderer) {
      fprintf(stderr, "JASSUB: ass_renderer_init failed!\n");
      exit(3);
    }
    ass_set_extract_fonts(ass_library, true);

    resizeCanvas(canvas_w, canvas_h, canvas_w, canvas_h);

    reloadFonts();
  }

  void setLogLevel(int level) {
    log_level = level;
  }

  bool createTrackMem(std::string buf) {
    removeTrack();
    track = ass_read_memory(ass_library, buf.data(), buf.size(), NULL);
    if (!track) {
      fprintf(stderr, "JASSUB: Failed to start a track\n");
      return false;
    }

    trackColorSpace = track->YCbCrMatrix;
    return true;
  }

  void removeTrack() {
    if (track != NULL) {
      ass_free_track(track);
      track = NULL;
    }
  }

  void resizeCanvas(int canvas_w, int canvas_h, int video_w, int video_h) {
    ass_set_storage_size(ass_renderer, video_w, video_h);
    ass_set_frame_size(ass_renderer, canvas_w, canvas_h);
    this->canvas_h = canvas_h;
    this->canvas_w = canvas_w;
  }

  emscripten::val rawRender(double tm, int force) {
    int changed = 0;
    ASS_Image *imgs = track ? ass_render_frame(ass_renderer, track, (long long)(tm * 1e+3 + 0.5), &changed) : NULL;
    // The canvas still shows an unchanged frame. A changed frame with no images clears the canvas.
    if (changed == 0 && !force) return emscripten::val::null();

    frameImages.clear();

    for (ASS_Image *img = imgs; img; img = img->next) {
      // libass returns clipped images with zero size.
      if (img->w <= 0 || img->h <= 0) continue;
      frameImages.insert(frameImages.end(), {
        img->w, img->h, img->dst_x, img->dst_y,
        (int32_t)(uintptr_t)img->bitmap, (int32_t)img->color, img->stride, (int32_t)img->cache_id
      });
    }
    return emscripten::val(emscripten::typed_memory_view(frameImages.size(), frameImages.data()));
  }

  emscripten::val getEvents() {
    emscripten::val arr = emscripten::val::array();
    if (!track) return arr;
    for (int i = 0; i < track->n_events; i++) {
      ASS_Event &evt = track->events[i];
      emscripten::val obj = emscripten::val::object();
      obj.set("Start", (uint32_t)evt.Start);
      obj.set("Duration", (uint32_t)evt.Duration);
      obj.set("ReadOrder", evt.ReadOrder);
      obj.set("Layer", evt.Layer);
      obj.set("Style", evt.Style);
      obj.set("MarginL", evt.MarginL);
      obj.set("MarginR", evt.MarginR);
      obj.set("MarginV", evt.MarginV);
      obj.set("Name", evt.Name ? std::string(evt.Name) : "");
      obj.set("Text", evt.Text ? std::string(evt.Text) : "");
      obj.set("Effect", evt.Effect ? std::string(evt.Effect) : "");
      arr.call<emscripten::val>("push", obj);
    }
    return arr;
  }

  emscripten::val getStyles() {
    emscripten::val arr = emscripten::val::array();
    if (!track) return arr;
    for (int i = 0; i < track->n_styles; i++) {
      ASS_Style &style = track->styles[i];
      emscripten::val obj = emscripten::val::object();
      obj.set("Name", style.Name ? std::string(style.Name) : "");
      obj.set("FontName", style.FontName ? std::string(style.FontName) : "");
      obj.set("FontSize", style.FontSize);
      obj.set("PrimaryColour", style.PrimaryColour);
      obj.set("SecondaryColour", style.SecondaryColour);
      obj.set("OutlineColour", style.OutlineColour);
      obj.set("BackColour", style.BackColour);
      obj.set("Bold", style.Bold);
      obj.set("Italic", style.Italic);
      obj.set("Underline", style.Underline);
      obj.set("StrikeOut", style.StrikeOut);
      obj.set("ScaleX", style.ScaleX);
      obj.set("ScaleY", style.ScaleY);
      obj.set("Spacing", style.Spacing);
      obj.set("Angle", style.Angle);
      obj.set("BorderStyle", style.BorderStyle);
      obj.set("Outline", style.Outline);
      obj.set("Shadow", style.Shadow);
      obj.set("Alignment", style.Alignment);
      obj.set("MarginL", style.MarginL);
      obj.set("MarginR", style.MarginR);
      obj.set("MarginV", style.MarginV);
      obj.set("Encoding", style.Encoding);
      obj.set("treat_fontname_as_pattern", style.treat_fontname_as_pattern);
      obj.set("Blur", style.Blur);
      obj.set("Justify", style.Justify);
      arr.call<emscripten::val>("push", obj);
    }
    return arr;
  }

  void quitLibrary() {
    removeTrack();
    ass_renderer_done(ass_renderer);
    ass_library_done(ass_library);
    free(defaultFont);
  }

  void setDefaultFont(emscripten::val name) {
    free(defaultFont);
    defaultFont = copyString(name);
    reloadFonts();
  }

  void reloadFonts() {
    ass_set_fonts(ass_renderer, NULL, defaultFont, ASS_FONTPROVIDER_NONE, NULL, 1);
  }

  void addFont(emscripten::val name, int data, unsigned long data_size) {
    char *ptr = copyString(name);
    ass_add_font(ass_library, ptr, (char *)data, (size_t)data_size);
    free(ptr);
    free((char *)data);
  }

  void setMargin(int top, int bottom, int left, int right) {
    ass_set_margins(ass_renderer, top, bottom, left, right);
  }

  unsigned setThreads(int threads) {
    return ass_set_threads(ass_renderer, threads);
  }

  // ass_free_event does not remove the entry from the array.
  bool removeEvent(int eid) {
    if (!track || eid < 0 || eid >= track->n_events) return false;
    ass_free_event(track, eid);
    memmove(track->events + eid, track->events + eid + 1, (track->n_events - eid - 1) * sizeof(ASS_Event));
    track->n_events--;
    return true;
  }

  bool removeStyle(int sid) {
    if (!track || sid < 0 || sid >= track->n_styles) return false;
    ass_free_style(track, sid);
    memmove(track->styles + sid, track->styles + sid + 1, (track->n_styles - sid - 1) * sizeof(ASS_Style));
    track->n_styles--;

    if (track->default_style == sid) track->default_style = 0;
    else if (track->default_style > sid) track->default_style--;

    for (int i = 0; i < track->n_events; i++) {
      int &style = track->events[i].Style;
      if (style == sid) style = track->default_style;
      else if (style > sid) style--;
    }
    return true;
  }

  bool removeAllEvents() {
    if (!track) return false;
    ass_flush_events(track);
    return true;
  }

  bool pruneEvents(double deadline) {
    if (!track) return false;
    ass_prune_events(track, (long long)deadline);
    return true;
  }

  bool configurePrune(double delay) {
    if (!track) return false;
    ass_configure_prune(track, (long long)delay);
    return true;
  }

  void setMemoryLimits(int glyph_limit, int bitmap_cache_limit) {
    ass_set_cache_limits(ass_renderer, glyph_limit, bitmap_cache_limit);
  }

  bool processData(const std::string &data) {
    if (!track) return false;
    ass_process_data(track, data.data(), data.size());
    return true;
  }

  bool processChunk(const std::string &data, double timecode, double duration) {
    if (!track) return false;
    ass_process_chunk(track, data.data(), data.size(), (long long)timecode, (long long)duration);
    return true;
  }

  bool createEvent(emscripten::val obj) {
    if (!track) return false;
    return setEvent(ass_alloc_event(track), obj);
  }

  bool setEvent(int index, emscripten::val obj) {
    if (!track || index < 0 || index >= track->n_events) return false;
    ASS_Event &evt = track->events[index];
    auto read = [&](const char *key) { return obj[key]; };

    auto v = read("Start");    if (!v.isUndefined()) evt.Start = v.as<uint32_t>();
    v = read("Duration");      if (!v.isUndefined()) evt.Duration = v.as<uint32_t>();
    v = read("ReadOrder");     if (!v.isUndefined()) evt.ReadOrder = v.as<int>();
    v = read("Layer");         if (!v.isUndefined()) evt.Layer = v.as<int>();
    v = read("Style");         if (!v.isUndefined()) evt.Style = v.as<int>();
    v = read("MarginL");       if (!v.isUndefined()) evt.MarginL = v.as<int>();
    v = read("MarginR");       if (!v.isUndefined()) evt.MarginR = v.as<int>();
    v = read("MarginV");       if (!v.isUndefined()) evt.MarginV = v.as<int>();
    v = read("Name");          if (!v.isUndefined()) { free(evt.Name); evt.Name = copyString(v); }
    v = read("Text");          if (!v.isUndefined()) { free(evt.Text); evt.Text = copyString(v); }
    v = read("Effect");        if (!v.isUndefined()) { free(evt.Effect); evt.Effect = copyString(v); }
    return true;
  }

  bool createStyle(emscripten::val obj) {
    if (!track) return false;
    int sid = ass_alloc_style(track);
    if (sid < 0) return false;
    // libass reads the names of every style, so they can not be NULL
    track->styles[sid].Name = strdup("");
    track->styles[sid].FontName = strdup("");
    return setStyle(sid, obj);
  }

  bool setStyle(int index, emscripten::val obj) {
    if (!track || index < 0 || index >= track->n_styles) return false;
    ASS_Style &style = track->styles[index];
    applyStyleStringFields(style, obj);
    applyStyleCommonFields(style, obj);
    return true;
  }

  void styleOverride(emscripten::val obj) {
    ASS_Style style = {};
    style.ScaleX = 1.0;
    style.ScaleY = 1.0;
    applyStyleCommonFields(style, obj);
    auto fontName = obj["FontName"];
    style.FontName = fontName.isUndefined() ? strdup(defaultFont) : copyString(fontName);

    int set_force_flags = ASS_OVERRIDE_BIT_STYLE | ASS_OVERRIDE_BIT_SELECTIVE_FONT_SCALE;

    ass_set_selective_style_override_enabled(ass_renderer, set_force_flags);
    ass_set_selective_style_override(ass_renderer, &style);
    ass_set_font_scale(ass_renderer, 0.3);

    free(style.FontName);
  }

  void disableStyleOverride() {
    ass_set_selective_style_override_enabled(ass_renderer, 0);
    ass_set_font_scale(ass_renderer, 1);
  }
};

EMSCRIPTEN_BINDINGS(JASSUB) {
  emscripten::class_<JASSUB>("JASSUB").constructor<int, int, emscripten::val>()
    .function("setLogLevel", &JASSUB::setLogLevel)
    .function("createTrackMem", &JASSUB::createTrackMem)
    .function("removeTrack", &JASSUB::removeTrack)
    .function("resizeCanvas", &JASSUB::resizeCanvas)
    .function("quitLibrary", &JASSUB::quitLibrary)
    .function("addFont", &JASSUB::addFont)
    .function("reloadFonts", &JASSUB::reloadFonts)
    .function("setMargin", &JASSUB::setMargin)
    .function("getEvents", &JASSUB::getEvents)
    .function("getStyles", &JASSUB::getStyles)
    .function("createEvent", &JASSUB::createEvent)
    .function("setEvent", &JASSUB::setEvent)
    .function("createStyle", &JASSUB::createStyle)
    .function("setStyle", &JASSUB::setStyle)
    .function("removeEvent", &JASSUB::removeEvent)
    .function("setThreads", &JASSUB::setThreads)
    .function("removeStyle", &JASSUB::removeStyle)
    .function("removeAllEvents", &JASSUB::removeAllEvents)
    .function("pruneEvents", &JASSUB::pruneEvents)
    .function("configurePrune", &JASSUB::configurePrune)
    .function("setMemoryLimits", &JASSUB::setMemoryLimits)
    .function("processData", &JASSUB::processData)
    .function("processChunk", &JASSUB::processChunk)
    .function("rawRender", &JASSUB::rawRender)
    .function("styleOverride", &JASSUB::styleOverride)
    .function("disableStyleOverride", &JASSUB::disableStyleOverride)
    .function("setDefaultFont", &JASSUB::setDefaultFont)
    .property("trackColorSpace", &JASSUB::trackColorSpace);
}
