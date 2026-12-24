/* Follows every mark of a footnote, and every way back, in a viewer of any
 * page: where it leads is then in the view, and back is where it was. */
static void follow_notes(const amdt_document *doc, amdt_viewer *v, const void *page,
                         amdt_status (*target)(const void *, uint32_t, amdt_page_rect *, uint32_t, uint32_t *))
{
    uint32_t i, j, found = 0;
    for (i = 0; i < amdt_node_count(doc); ++i) {
        const amdt_node *n = amdt_get_node(doc, i);
        amdt_view label;
        amdt_viewer_state before, now;
        amdt_viewer_event e;
        int back;
        if (!n->footnote) continue;
        label = amdt_string(doc, n->target);
        back = amdt_string(doc, amdt_get_node(doc, n->first_child)->text).data[0] == '^';
        CHECK(n->kind == AMDT_LINK && n->leads_to != AMDT_NONE && back == (n->leads_to < i));
        /* the other end: a link with the same label inside the block that this one leads to */
        for (j = 0; j < amdt_node_count(doc); ++j) {
            const amdt_node *m = amdt_get_node(doc, j);
            amdt_view other;
            uint32_t up;
            if (!m->footnote || (j < i) != back) continue;
            other = amdt_string(doc, m->target);
            if (other.length != label.length || memcmp(other.data, label.data, label.length)) continue;
            for (up = j; up != AMDT_NONE && up != n->leads_to; up = amdt_get_node(doc, up)->parent) {}
            if (up != AMDT_NONE) break;
        }
        CHECK(j < amdt_node_count(doc));
        CHECK(amdt_viewer_focus_step(v, 1) == AMDT_OK);
        if (found & 1) { /* a click */
            amdt_page_rect r[4];
            uint32_t count;
            int32_t x, y;
            CHECK(target(page, i, r, 4, &count) == AMDT_OK && count);
            CHECK(amdt_viewer_scroll(v, 0, r[0].y > 50 ? r[0].y - 50 : 0) == AMDT_OK && amdt_viewer_state_get(v, &before) == AMDT_OK);
            x = (int32_t)(r[0].x + r[0].width / 2 - before.scroll_x); y = (int32_t)(r[0].y + r[0].height / 2 - before.scroll_y);
            CHECK(amdt_viewer_down(v, x, y) == AMDT_OK && amdt_viewer_up(v, x, y, &e) == AMDT_OK);
        } else CHECK(amdt_viewer_state_get(v, &before) == AMDT_OK && amdt_viewer_activate(v, i, &e) == AMDT_OK);
        CHECK(e.action.kind == AMDT_ACTION_LINK && e.action.node == i && e.navigation.kind == AMDT_NAV_ANCHOR);
        CHECK(amdt_viewer_state_get(v, &now) == AMDT_OK);
        {
            amdt_page_rect r[4];
            uint32_t count;
            CHECK(target(page, j, r, 4, &count) == AMDT_OK && count);
            CHECK(r[0].y >= now.scroll_y && r[0].y + r[0].height <= now.scroll_y + now.height);
        }
        if (now.scroll_y != before.scroll_y) CHECK(amdt_viewer_back(v));
        CHECK(amdt_viewer_state_get(v, &now) == AMDT_OK && now.scroll_y == before.scroll_y);
        ++found;
    }
    CHECK(found == 18);
}
