#include <md4c.h>

static int noop_block(MD_BLOCKTYPE, void *, void *) { return 0; }
static int noop_span(MD_SPANTYPE, void *, void *) { return 0; }
static int noop_text(MD_TEXTTYPE, const MD_CHAR *, MD_SIZE, void *) { return 0; }

int main() {
    MD_PARSER p{};
    p.enter_block = noop_block;
    p.leave_block = noop_block;
    p.enter_span = noop_span;
    p.leave_span = noop_span;
    p.text = noop_text;
    const char *src = "# hi\n";
    return md_parse(src, 5, &p, nullptr) == 0 ? 0 : 1;
}
