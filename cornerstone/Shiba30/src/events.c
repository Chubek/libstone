#include "shiba30.h"
#define MULIB_IMPL_XTAS
#define MULIB_IMPL_DSDOM
#define MULIB_IMPL_XML
#define MULIB_IMPL_STRBUF
#define MULIB_IMPL_UTF8
#include "mulib-xtas.h"

struct stream {
    sh_event emit;
    void *user;
};
static int send_event(void *user, const mulib_xtas_event_t *event) {
    struct stream *s = user;
    static const char *names[] = {"enter", "text", "leave"};
    return s->emit(s->user, names[event->kind],
                   event->kind == MULIB_XTAS_TEXT ? event->text : event->name, event->depth);
}
int stream_xml(const char *xml, size_t size, sh_event emit, void *user) {
    struct stream s = {emit, user};
    mulib_xml_error_t error;
    mulib_xml_node_t *doc = mulib_xml_parse(xml, size, &error);
    if (!doc) return -1;
    int result = mulib_xtas_stream(doc, send_event, &s);
    mulib_xml_destroy(doc);
    return result;
}
