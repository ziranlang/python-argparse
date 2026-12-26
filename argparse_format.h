/* Help renders the same argument specifications used by the parser. */
static Value ap_fold(Value text) {
  Value words = zx_array();
  size_t n = zx_length(text);
  for (size_t i = 0; i < n;) {
    if (zx_char_code(text, i) <= 32) {
      i++;
      continue;
    }
    size_t start = i++;
    while (i < n && zx_char_code(text, i) > 32) {
      i++;
    }
    zxv_append(words, zxv_units(text, start, i - start));
  }
  return py_join(zx(" "), words);
}

static Value ap_description(Value format, Value text) {
  if (py_absent(text) || zx_equal(text, "==SUPPRESS==")) {
    return zx("");
  }
  return zx_equal(format, "raw") || zx_equal(format, "text") ? text : ap_fold(text);
}

static Value ap_label(Value self, Value sp, int usage) {
  Value names = zx_get(sp, "names"), act = zx_get(sp, "action"),
        dest = zx_get(sp, "dest");
  int pos = zx_truth(zx_get(sp, "positional"));
  Value label = pos ? zx("") : (usage ? zx_get(names, 0) : py_join(zx(", "), names));
  if (ap_no_value(act)) {
    return zx_equal(act, "boolean") ? py_join(zx(usage ? " | " : ", "), names) : label;
  }
  Value metavar = zx_get(sp, "metavar");
  Value choices = zx_get(sp, "choices");
  if (py_absent(metavar) && !py_absent(choices)) {
    metavar = zx_join("{", py_join_str(zx(","), py_to_array(choices)), "}");
  }
  if (py_absent(metavar)) {
    Value type = zx_get(sp, "type");
    if (zx_equal(zx_get(self, "_style"), "type") && !py_absent(type)) {
      metavar = zxv_is_string(type) ? type : zx_get(type, "__name__");
      if (py_absent(metavar)) {
        metavar = zx_get(type, "name");
      }
    }
    if (py_absent(metavar)) {
      metavar = pos ? dest : py_upper(dest);
    }
  }
  Value nargs = zx_get(sp, "nargs");
  if (usage || !pos) {
    if (zx_equal(nargs, "?")) {
      metavar = zx_join("[", metavar, "]");
    } else if (zx_equal(nargs, "*")) {
      metavar = zx_join("[", metavar, " ...]");
    } else if (zx_equal(nargs, "+")) {
      metavar = zx_join(metavar, " [", metavar, " ...]");
    } else if (zx_equal(nargs, "...")) {
      metavar = zx("...");
    } else if (zxv_is_number(nargs)) {
      Value token = metavar;
      for (int i = 1; i < zx_number(nargs); i++) {
        metavar = zx_join(metavar, " ", token);
      }
    }
  }
  return pos ? metavar : zx_join(label, " ", metavar);
}

static Value spaces(int n) {
  Value s = zx("");
  while (n-- > 0) {
    s = zx_join(s, " ");
  }
  return s;
}

/* Reserve two terminal columns as Python's HelpFormatter does. Keep each
 * option and its metavariables together when wrapping the usage line. */
static int help_width(void) {
  const char *columns = getenv("COLUMNS");
  int width = columns ? atoi(columns) : 0;
  return width > 0 ? width - 2 : 78;
}

static Value usage_lines(Value parts, int width) {
  Value line = zx_get(parts, 0), out = zx("");
  int indent = (int)zx_length(line) + 1;
  if (indent > width * 3 / 4) {
    indent = 7;
  }
  for (int i = 1; i < zx_length(parts); i++) {
    Value part = zx_get(parts, i);
    if ((int)(zx_length(line) + 1 + zx_length(part)) > width) {
      out = zx_join(out, line, "\n");
      line = zx_join(spaces(indent), part);
    } else {
      line = zx_join(line, " ", part);
    }
  }
  return zx_join(out, line, "\n");
}

static Value ap_format_usage(Value self, Value args) {
  (void)args;
  Value prog = zx_get(self, "prog"), custom = zx_get(self, "usage");
  Value prefix = zx_get(self, "_prefix"), width = zx_get(self, "_width");
  if (py_absent(prefix)) {
    prefix = zx("usage: ");
  }
  if (zx_equal(custom, "==SUPPRESS==")) {
    return zx("");
  }
  if (!py_absent(custom)) {
    return zx_join(prefix, py_replace(custom, zx("%(prog)s"), prog), "\n");
  }
  Value parts = zx_list(zx_join(prefix, prog)), specs = zx_get(self, "_specs");
  for (int pos = 0; pos < 2; pos++) {
    for (int i = 0; i < zx_length(specs); i++) {
      Value sp = zx_get(specs, i);
      if (zx_truth(zx_get(sp, "positional")) != pos ||
          zx_equal(zx_get(sp, "help"), "==SUPPRESS==")) {
        continue;
      }
      Value group = zx_get(sp, "_exclusive"), label = ap_label(self, sp, 1);
      if (!py_absent(group)) {
        Value members = zx_get(group, "members");
        if (!zx_equal(zx_get(members, 0), sp)) {
          continue;
        }
        for (int j = 1; j < zx_length(members); j++) {
          label = zx_join(label, " | ", ap_label(self, zx_get(members, j), 1));
        }
        label = zx_truth(zx_get(group, "required")) ? zx_join("(", label, ")")
                                                    : zx_join("[", label, "]");
      } else if (!pos && !zx_truth(zx_get(sp, "required"))) {
        label = zx_join("[", label, "]");
      }
      zxv_append(parts, label);
    }
  }
  Value subs = zx_get(self, "_subs");
  if (!py_absent(subs)) {
    zxv_append(parts, zx_join("{", py_join(zx(","), zxv_own_keys(zx_get(subs, "_map"))),
                              "} ..."));
  }
  return usage_lines(parts, py_absent(width) ? help_width() : (int)zx_number(width));
}

static Value format_action(Value self, Value sp, Value label, int indent, int col) {
  Value help = zx_get(sp, "help"), style = zx_get(self, "_style"), body = zx("");
  body = zx_join(body, spaces(indent), label);
  if (zx_truth(help)) {
    int gap = col - indent - (int)zx_length(label);
    if (gap < 2) {
      body = zx_join(body, "\n");
      gap = col;
    }
    Value def = zx_get(sp, "default");
    Value desc = py_absent(def)              ? zx("None")
                 : zx_equal(def, zx_bool(1)) ? zx("True")
                 : zx_equal(def, zx_bool(0)) ? zx("False")
                                             : zx_text(def);
    if (zx_equal(style, "defaults") && !zx_equal(def, "==SUPPRESS==") &&
        !zx_truth(zx_get(sp, "positional")) &&
        zxv_find(help, zx("%(default)s"), 0) < 0) {
      help = zx_join(help, " (default: ", desc, ")");
    }
    help = py_replace(help, zx("%(default)s"), desc);
    help = zx_equal(style, "text")
               ? py_join(zx_join("\n", spaces(col)), py_split(help, zx("\n")))
               : ap_fold(help);
    body = zx_join(body, spaces(gap), help);
  }
  return body;
}

static Value ap_format_help(Value self, Value args) {
  Value out = ap_format_usage(self, args), style = zx_get(self, "_style");
  Value desc = ap_description(style, zx_get(self, "description"));
  if (zx_truth(desc)) {
    out = zx_join(out, "\n", desc, "\n");
  }
  Value specs = zx_get(self, "_specs"), groups = zx_get(self, "_groups"),
        labels = zx_array();
  int col = 4;
  for (int i = 0; i < zx_length(specs); i++) {
    Value spec = zx_get(specs, i), label = ap_label(self, spec, 0);
    zx_set(labels, i, label);
    int w = (int)zx_length(label) + 4;
    if (w > col && !zx_equal(zx_get(spec, "help"), "==SUPPRESS==")) {
      col = w > 24 ? 24 : w;
    }
  }
  for (int g = 0; g < zx_length(groups); g++) {
    Value group = zx_get(groups, g), body = zx("");
    for (int i = 0; i < zx_length(specs); i++) {
      Value sp = zx_get(specs, i), help = zx_get(sp, "help");
      if (!zx_equal(zx_get(sp, "_group"), group) || zx_equal(help, "==SUPPRESS==")) {
        continue;
      }
      body = zx_join(body, format_action(self, sp, zx_get(labels, i), 2, col), "\n");
    }
    if (zx_truth(body)) {
      out = zx_join(out, "\n", zx_get(group, "title"), ":\n");
      Value description = ap_description(style, zx_get(group, "description"));
      if (zx_truth(description)) {
        out = zx_join(out, "  ", description, "\n\n");
      }
      out = zx_join(out, body);
    }
  }
  Value epilog = ap_description(style, zx_get(self, "epilog"));
  if (zx_truth(epilog)) {
    out = zx_join(out, "\n", epilog, "\n");
  }
  return out;
}

/* HelpFormatter builds a tree. Defer rendering until every action has had
 * a chance to contribute to the shared alignment column. */
static Value fmt_add(Value self, const char *kind, Value value) {
  Value section = zx_get(self, "_current");
  zxv_append(zx_get(section, "items"), zx_props("kind", kind, "value", value));
  return zx_null();
}

static Value fmt_text(Value self, Value args) {
  Value text = zx_get(args, 0);
  if (!py_absent(text) && !zx_equal(text, "==SUPPRESS==")) {
    fmt_add(self, "text", text);
  }
  return zx_null();
}

static Value fmt_start(Value self, Value args) {
  Value parent = zx_get(self, "_current");
  int indent = (int)zx_number(zx_get(parent, "indent")) +
               (int)zx_number(zx_get(self, "_increment"));
  Value section = zx_props("parent", parent, "heading", zx_get(args, 0), "indent",
                           indent, "items", zx_array());
  fmt_add(self, "section", section);
  zx_set(self, "_current", section);
  return zx_null();
}

static Value fmt_end(Value self, Value args) {
  (void)args;
  Value parent = zx_get(zx_get(self, "_current"), "parent");
  if (py_absent(parent)) {
    py_throw("AssertionError", "Section stack underflow");
  }
  zx_set(self, "_current", parent);
  return zx_null();
}

static Value fmt_usage(Value self, Value args) {
  Value kw;
  size_t n = ap_split_opts(args, &kw);
  /* A positional nil from Lua requests automatic usage, just like None.
   * It occupies the first slot even though its ZX value is undefined. */
  Value usage = n ? zx_get(args, 0) : py_require_arg(args, n, 0, kw, "usage"),
        actions = py_require_arg(args, n, 1, kw, "actions"),
        groups = py_require_arg(args, n, 2, kw, "groups");
  if (!zx_equal(usage, "==SUPPRESS==")) {
    Value request = zx_props(
        "prog", zx_get(self, "_prog"), "usage", usage, "_specs", actions, "_exclusive",
        groups, "_style", zx_get(self, "_style"), "_prefix",
        py_arg(args, n, 3, kw, "prefix", zx_null()), "_width", zx_get(self, "_width"));
    fmt_add(self, "usage", request);
  }
  return zx_null();
}

static void fmt_action(Value self, Value action) {
  if (zx_equal(zx_get(action, "help"), "==SUPPRESS==")) {
    return;
  }
  int indent = (int)zx_number(zx_get(zx_get(self, "_current"), "indent"));
  int column = indent + (int)zx_length(ap_label(self, action, 0)) + 2;
  int max = (int)zx_number(zx_get(self, "_max"));
  if (column > max) {
    column = max;
  }
  if (column > zx_number(zx_get(self, "_column"))) {
    zx_set(self, "_column", zx(column));
  }
  fmt_add(self, "argument", action);
}

static Value fmt_one(Value self, Value args) {
  fmt_action(self, zx_get(args, 0));
  return zx_null();
}

static Value fmt_many(Value self, Value args) {
  Value actions = py_to_array(zx_get(args, 0));
  for (int i = 0; i < zx_length(actions); i++) {
    fmt_action(self, zx_get(actions, i));
  }
  return zx_null();
}

static Value fmt_paragraph(Value self, Value value, int indent) {
  Value style = zx_get(self, "_style");
  Value text =
      ap_description(style, py_replace(value, zx("%(prog)s"), zx_get(self, "_prog")));
  if (!zx_truth(text)) {
    return zx("");
  }
  Value padding = spaces(indent), separator = zx_join("\n", padding);
  if (zx_equal(style, "raw") || zx_equal(style, "text")) {
    return zx_join(padding, py_join(separator, py_split(text, zx("\n"))));
  }
  int width = (int)zx_number(zx_get(self, "_width")) - indent;
  Value words = py_split(text, zx(" ")), lines = zx_array(), line = zx("");
  for (int i = 0; i < zx_length(words); i++) {
    Value word = zx_get(words, i);
    if (zx_truth(line) && (int)(zx_length(line) + 1 + zx_length(word)) > width) {
      zxv_append(lines, line);
      line = zx("");
    }
    line = zx_truth(line) ? zx_join(line, " ", word) : word;
  }
  zxv_append(lines, line);
  return zx_join(padding, py_join(separator, lines));
}

static Value fmt_section(Value self, Value section) {
  Value items = zx_get(section, "items"), out = zx(""),
        heading = zx_get(section, "heading");
  int indent = (int)zx_number(zx_get(section, "indent")), previous_argument = 0;
  for (int i = 0; i < zx_length(items); i++) {
    Value item = zx_get(items, i), kind = zx_get(item, "kind"),
          value = zx_get(item, "value"), part;
    int argument = zx_equal(kind, "argument");
    if (argument) {
      part = format_action(self, value, ap_label(self, value, 0), indent,
                           (int)zx_number(zx_get(self, "_column")));
    } else if (zx_equal(kind, "section")) {
      part = fmt_section(self, value);
    } else if (zx_equal(kind, "usage")) {
      part = ap_format_usage(value, zx_array());
      if (zx_length(part)) {
        part = zxv_units(part, 0, zx_length(part) - 1);
      }
    } else {
      part = fmt_paragraph(self, value, indent);
    }
    if (zx_truth(part)) {
      if (zx_truth(out)) {
        out = zx_join(out, argument && previous_argument ? "\n" : "\n\n");
      }
      out = zx_join(out, part);
      previous_argument = argument;
    }
  }
  if (zx_truth(out) && !py_absent(heading) && !zx_equal(heading, "==SUPPRESS==")) {
    out = zx_join(spaces(indent - (int)zx_number(zx_get(self, "_increment"))), heading,
                  ":\n", out);
  }
  return out;
}

static Value fmt_help(Value self, Value args) {
  (void)args;
  Value out = fmt_section(self, zx_get(self, "_root"));
  return zx_truth(out) ? zx_join(out, "\n") : out;
}

static Value formatter(Value style, Value args) {
  Value kw;
  size_t n = ap_split_opts(args, &kw);
  Value root = zx_props("items", zx_array(), "indent", 0);
  Value width = py_arg(args, n, 3, kw, "width", zx_null());
  if (py_absent(width)) {
    width = zx(help_width());
  }
  Value increment = py_arg(args, n, 1, kw, "indent_increment", zx(2));
  int limit = (int)zx_number(width) - 20;
  int maximum = (int)zx_number(py_arg(args, n, 2, kw, "max_help_position", zx(24)));
  if (limit < zx_number(increment) * 2) {
    limit = (int)zx_number(increment) * 2;
  }
  Value obj =
      zx_props("_style", style, "_root", root, "_current", root, "_prog",
               py_require_arg(args, n, 0, kw, "prog"), "_increment", increment, "_max",
               maximum < limit ? maximum : limit, "_width", width, "_column", 0);
  zx_set(obj, "start_section", zxv_bind(fmt_start, obj));
  zx_set(obj, "end_section", zxv_bind(fmt_end, obj));
  zx_set(obj, "add_text", zxv_bind(fmt_text, obj));
  zx_set(obj, "add_usage", zxv_bind(fmt_usage, obj));
  zx_set(obj, "add_argument", zxv_bind(fmt_one, obj));
  zx_set(obj, "add_arguments", zxv_bind(fmt_many, obj));
  zx_set(obj, "format_help", zxv_bind(fmt_help, obj));
  return obj;
}

static void ap_write(Value text, FILE *stream) {
  char *s = py_cstr(text, NULL);
  fputs(s, stream);
  free(s);
  fflush(stream);
}

static Value ap_print(Value ctx, Value args) {
  Value kw;
  size_t n = py_split_args(args, &kw);
  Value file = py_arg(args, n, 0, kw, "file", zx_null());
  Value self = zx_get(ctx, "parser");
  Value out = zx_truth(zx_get(ctx, "help")) ? ap_format_help(self, args)
                                            : ap_format_usage(self, args);
  if (py_absent(file)) {
    ap_write(out, stdout);
  } else {
    zx_method(file, "write", out);
  }
  return zx_null();
}

static Value ap_exit(Value self, Value args) {
  (void)self;
  Value kw;
  size_t n = py_split_args(args, &kw);
  Value status = py_arg(args, n, 0, kw, "status", zx(0)),
        message = py_arg(args, n, 1, kw, "message", zx_null());
  if (zx_truth(message)) {
    ap_write(message, stderr);
  }
  zxv_throw(zx_props("kind", "SystemExit", "message", zx_text(status), "code", status));
  return zx_null();
}

static Value ap_error(Value self, Value args) {
  Value kw;
  size_t n = py_split_args(args, &kw);
  Value message = py_require_arg(args, n, 0, kw, "message");
  ap_write(ap_format_usage(self, args), stderr);
  return ap_exit(self,
                 zx_list(2, zx_join(zx_get(self, "prog"), ": error: ", message, "\n")));
}
