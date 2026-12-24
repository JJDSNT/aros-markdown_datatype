/* ViewHandle() and ViewSelection() of view.h, for both renderers: each includes
 * this once, after its struct MarkdownView, struct Operation, Run() and
 * Publish(). */
static amdt_status TakeSelection(struct MarkdownView *view, char **text, ULONG *length)
{
    size_t      size;
    amdt_status status;

    *text = NULL;
    if (!amdt_viewer_selection(view->viewer))
        return AMDT_OK;
    status = amdt_viewer_copy_selection(view->viewer, NULL, 0, &size);
    if (status != AMDT_OK)
        return status;
    if (!(*text = malloc(size + 1)))
        return AMDT_OUT_OF_MEMORY;
    *length = size;
    return amdt_viewer_copy_selection(view->viewer, *text, size + 1, &size);
}

/* Links inside the document are followed by the viewer itself. */
static amdt_status Opened(struct MarkdownView *view, const amdt_viewer_event *event, struct ViewResult *result)
{
    size_t      size;
    amdt_status status;

    if (event->action.kind == AMDT_ACTION_LINK)
        result->link = event->navigation;
    if (event->action.kind != AMDT_ACTION_COPY_CODE)
        return AMDT_OK;
    status = amdt_action_copy_code(view->doc, event->action, NULL, 0, &size);
    if (status != AMDT_OK)
        return status;
    if (!(result->text = malloc(size + 1)))
        return AMDT_OUT_OF_MEMORY;
    result->length = size;
    return amdt_action_copy_code(view->doc, event->action, result->text, size + 1, &size);
}

static amdt_status DoHandle(struct Operation *op)
{
    struct MarkdownView  *view   = op->view;
    amdt_viewer          *viewer = view->viewer;
    struct ViewResult    *result = op->result;
    const amdt_selection *s;
    amdt_selection        before;
    amdt_viewer_state     was, is;
    amdt_viewer_event     event;
    amdt_status           status = AMDT_OK;
    ULONG                 outlined = amdt_viewer_outlined(viewer), pressed = amdt_viewer_pressed(viewer);
    BOOL                  had;

    s = amdt_viewer_selection(viewer);
    if ((had = s != NULL))
        before = *s;
    amdt_viewer_state_get(viewer, &was);

    switch (op->input)
    {
    case VIEW_DOWN:
        status = amdt_viewer_down(viewer, op->x, op->y);
        break;
    case VIEW_WORD:
        status = amdt_viewer_select_word(viewer, op->x, op->y);
        break;
    case VIEW_MOVE:
        status = amdt_viewer_move(viewer, op->x, op->y);
        break;
    case VIEW_TICK:
        status = amdt_viewer_drag_scroll(viewer, op->x, op->y);
        break;
    case VIEW_UP:
        status = amdt_viewer_up(viewer, op->x, op->y, &event);
        if (status == AMDT_OK)
            status = Opened(view, &event, result);
        break;
    case VIEW_CANCEL:
        amdt_viewer_cancel(viewer);
        amdt_viewer_hover(viewer, -1, -1);
        break;
    case VIEW_HOVER:
        status = amdt_viewer_hover(viewer, op->x, op->y);
        break;
    case VIEW_CLEAR:
        status = amdt_viewer_selection_set(viewer, NULL);
        break;
    case VIEW_NEXT:
    case VIEW_PREVIOUS:
        status = amdt_viewer_focus_step(viewer, op->input == VIEW_NEXT ? 1 : -1);
        break;
    case VIEW_OPEN:
        if (amdt_viewer_focus(viewer))
        {
            status = amdt_viewer_activate(viewer, amdt_viewer_focus(viewer), &event);
            if (status == AMDT_OK)
                status = Opened(view, &event, result);
        }
        break;
    case VIEW_BACK:
        if (!amdt_viewer_back(viewer))
        {
            ULONG page = was.height > 2 * VIEW_VERT_UNIT ? was.height - VIEW_VERT_UNIT : VIEW_VERT_UNIT;

            status = amdt_viewer_scroll(viewer, was.scroll_x, was.scroll_y > page ? was.scroll_y - page : 0);
        }
        break;
    case VIEW_STEP:
    case VIEW_LINE:
        status = op->input == VIEW_STEP ? amdt_viewer_step(viewer, op->x, 1) : amdt_viewer_vertical(viewer, op->x, 1);
        if (status == AMDT_INVALID_ARGUMENT)
            status = AMDT_OK; /* a document without text */
        break;
    case VIEW_ALL:
        status = amdt_viewer_select_all(viewer);
        if (status == AMDT_INVALID_ARGUMENT)
            status = AMDT_OK;
        break;
    case VIEW_SHOW:
        status = amdt_viewer_show(viewer, op->place);
        break;
    }

    amdt_viewer_state_get(viewer, &is);
    s = amdt_viewer_selection(viewer);
    if (is.scroll_x != was.scroll_x || is.scroll_y != was.scroll_y)
    {
        Publish(view);
        result->scrolled = result->redraw = TRUE;
    }
    if (had != (s != NULL) || (s && memcmp(&before, s, sizeof(before))) || op->input == VIEW_UP ||
        op->input == VIEW_DOWN || op->input >= VIEW_NEXT || /* the caret is not compared */
        outlined != amdt_viewer_outlined(viewer) || pressed != amdt_viewer_pressed(viewer))
        result->redraw = TRUE;
    result->target = amdt_viewer_outlined(viewer);
    return status;
}

amdt_status ViewHandle(struct MarkdownView *view, enum ViewInput input, LONG x, LONG y, struct ViewResult *result)
{
    struct Operation op;

    memset(result, 0, sizeof(*result));
    memset(&op, 0, sizeof(op));
    op.run    = DoHandle;
    op.view   = view;
    op.input  = input;
    op.x      = x;
    op.y      = y;
    op.result = result;
    result->target = amdt_viewer_outlined(view->viewer);
    return Run(&op);
}

amdt_status ViewShow(struct MarkdownView *view, const amdt_selection *found, struct ViewResult *result)
{
    struct Operation op;
    amdt_selection   place = *found;

    memset(result, 0, sizeof(*result));
    memset(&op, 0, sizeof(op));
    op.run    = DoHandle;
    op.view   = view;
    op.input  = VIEW_SHOW;
    op.place  = &place;
    op.result = result;
    return Run(&op);
}

static amdt_status DoArrive(struct Operation *op)
{
    if (op->history)
        amdt_viewer_history_set(op->view->viewer, op->history);
    else
        amdt_viewer_begin(op->view->viewer, op->heading);
    Publish(op->view);
    return AMDT_OK;
}

amdt_status ViewArrive(struct MarkdownView *view, ULONG heading, const amdt_viewer_history *history)
{
    struct Operation op;

    memset(&op, 0, sizeof(op));
    op.run     = DoArrive;
    op.view    = view;
    op.heading = heading;
    op.history = history;
    return Run(&op);
}

static amdt_status DoHistory(struct Operation *op)
{
    amdt_viewer_history_get(op->view->viewer, op->left_as);
    return AMDT_OK;
}

void ViewHistory(struct MarkdownView *view, amdt_viewer_history *history)
{
    struct Operation op;

    memset(history, 0, sizeof(*history));
    memset(&op, 0, sizeof(op));
    op.run     = DoHistory;
    op.view    = view;
    op.left_as = history;
    Run(&op);
}

BOOL ViewCanBack(struct MarkdownView *view)
{
    amdt_viewer_state state;

    return amdt_viewer_state_get(view->viewer, &state) == AMDT_OK && state.can_back;
}

static amdt_status DoPlace(struct Operation *op)
{
    return amdt_viewer_place(op->view->viewer, op->place);
}

amdt_status ViewPlace(struct MarkdownView *view, amdt_selection *place)
{
    struct Operation op;

    memset(&op, 0, sizeof(op));
    op.run   = DoPlace;
    op.view  = view;
    op.place = place;
    return Run(&op);
}

static amdt_status DoSelection(struct Operation *op)
{
    return TakeSelection(op->view, &op->result->text, &op->result->length);
}

amdt_status ViewSelection(struct MarkdownView *view, char **text, ULONG *length)
{
    struct Operation  op;
    struct ViewResult result;
    amdt_status       status;

    memset(&result, 0, sizeof(result));
    memset(&op, 0, sizeof(op));
    op.run    = DoSelection;
    op.view   = view;
    op.result = &result;
    status    = Run(&op);
    if (status != AMDT_OK)
    {
        free(result.text);
        result.text = NULL;
    }
    *text   = result.text;
    *length = result.length;
    return status;
}
