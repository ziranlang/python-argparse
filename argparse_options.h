/* Option lookup and consumption are shared by all four parse methods. */
static Value option_spec(Value specs, Value name) {
  for (int i = 0; i < zx_length(specs); i++) {
    Value spec = zx_get(specs, i), opts = zx_get(spec, "option_strings");
    for (int j = 0; j < zx_length(opts); j++) {
      if (zx_equal(name, zx_get(opts, j))) {
        return spec;
      }
    }
  }
  return zx_null();
}

static Value long_option(Value parser, Value prefix, Value token) {
  if (!zx_truth(zx_get(parser, "allow_abbrev"))) {
    return zx_null();
  }
  Value specs = zx_get(parser, "_specs"), matches = zx_array();
  for (int i = 0; i < zx_length(specs); i++) {
    Value names = zx_get(zx_get(specs, i), "option_strings");
    for (int j = 0; j < zx_length(names); j++) {
      Value name = zx_get(names, j);
      if (zxv_starts_with(name, prefix)) {
        zxv_append(matches, name);
      }
    }
  }
  if (zx_length(matches) > 1) {
    parse_error(parser, zx_join("ambiguous option: ", token, " could match ",
                                py_join(zx(", "), matches)));
  }
  return zx_get(matches, 0);
}

static Value option_values(Value parser, Value spec, Value argv, size_t *at,
                           Value attached) {
  Value nargs = zx_get(spec, "nargs"), values = zx_array();
  int optional = zx_equal(nargs, "?"),
      many = zx_equal(nargs, "+") || zx_equal(nargs, "*");
  int limit = many ? -1 : zxv_is_number(nargs) ? (int)zx_number(nargs) : 1;
  int minimum = optional || zx_equal(nargs, "*") ? 0 : many ? 1 : limit;
  if (!py_absent(attached)) {
    zxv_append(values, attached);
  } else {
    while (*at + 1 < (size_t)zx_length(argv) && zx_length(values) != limit) {
      Value item = zx_get(argv, *at + 1);
      if (ap_is_option(item)) {
        break;
      }
      (*at)++;
      zxv_append(values, item);
    }
  }
  if (zx_length(values) < minimum) {
    char expected[48];
    snprintf(expected, sizeof expected, "expected %d arguments", minimum);
    Value message = many           ? zx("expected at least one argument")
                    : minimum == 1 ? zx("expected one argument")
                                   : zx(expected);
    option_error(parser, spec, message);
  }
  if (optional && !zx_length(values)) {
    Value constant = zx_get(spec, "const");
    return zxv_is_string(constant) ? convert_arg_value(parser, spec, constant)
                                   : constant;
  }
  for (int i = 0; i < zx_length(values); i++) {
    zx_set(values, i, convert_arg_value(parser, spec, zx_get(values, i)));
  }
  return optional || py_absent(nargs) ? zx_get(values, 0) : values;
}

static void record_option(Value parser, Value ns, Value seen, Value spec, Value name,
                          Value argv, size_t *at, Value attached) {
  Value dest = zx_get(spec, "dest"), act = zx_get(spec, "action");
  if (ap_no_value(act) && !py_absent(attached)) {
    option_error(parser, spec, zx_join("ignored explicit argument '", attached, "'"));
  }
  /* Different actions can write the same destination, e.g. --enable and --disable. */
  Value group = zx_get(spec, "_exclusive");
  if (!py_absent(group)) {
    Value members = zx_get(group, "members");
    for (int i = 0; i < zx_length(members); i++) {
      Value other = zx_get(members, i);
      if (!zx_equal(other, spec) && zx_truth(zx_get(seen, zx_get(other, "_index")))) {
        option_error(parser, spec,
                     zx_join("not allowed with argument ", argument_name(other)));
      }
    }
  }
  zx_set(seen, zx_get(spec, "_index"), zx_bool(1));
  if (zx_equal(act, "help")) {
    ap_write(ap_format_help(parser, zx_array()), stdout);
    ap_exit(parser, zx_array());
    return;
  }
  Value result;
  if (zx_equal(act, "boolean")) {
    result = zx_bool(!zxv_starts_with(name, zx("--no-")));
  } else if (zx_equal(act, "store_const") || zx_equal(act, "append_const")) {
    result = zx_get(spec, "const");
  } else if (zx_equal(act, "store_true") || zx_equal(act, "store_false")) {
    result = zx_bool(zx_equal(act, "store_true"));
  } else if (zx_equal(act, "count")) {
    result = zx(zx_number(zx_get(ns, dest)) + 1);
  } else {
    result = option_values(parser, spec, argv, at, attached);
  }
  if (zx_equal(act, "append") || zx_equal(act, "append_const") ||
      zx_equal(act, "extend")) {
    /* Copy mutable defaults before the first write, including nested append groups. */
    Value old = zx_get(ns, dest),
          items = zxv_is_array(old) ? py_list_copy(old) : zx_array();
    if (zx_equal(act, "extend")) {
      Value more = py_to_array(result);
      for (int i = 0; i < zx_length(more); i++) {
        zxv_append(items, zx_get(more, i));
      }
    } else {
      zxv_append(items, result);
    }
    result = items;
  }
  zx_set(ns, dest, result);
}

static int consume_option(Value parser, Value ns, Value seen, Value argv, size_t *at) {
  Value specs = zx_get(parser, "_specs"), token = zx_get(argv, *at);
  double length = zx_length(token), eq = zxv_find(token, zx("="), 0);
  Value name = eq < 0 ? token : zxv_units(token, 0, eq),
        attached = eq < 0 ? zx_undefined() : zxv_units(token, eq + 1, length - eq - 1);
  Value spec = option_spec(specs, name);
  if (py_absent(spec) && zxv_starts_with(name, zx("--"))) {
    name = long_option(parser, name, token);
    if (py_absent(name)) {
      return 0;
    }
    spec = option_spec(specs, name);
  }
  if (!py_absent(spec)) {
    record_option(parser, ns, seen, spec, name, argv, at, attached);
    return 1;
  }
  /* An exact option takes precedence. In a cluster, the first value-taking
   * action owns the remaining text, even when that text looks like flags. */
  for (int i = 1; i < zx_length(token); i++) {
    name = zx_join("-", zxv_units(token, i, 1));
    Value current = option_spec(specs, name);
    if (py_absent(current)) {
      if (i == 1) {
        return 0;
      }
      option_error(
          parser, spec,
          zx_join("ignored explicit argument '", zxv_units(token, i, length - i), "'"));
    }
    spec = current;
    int takes_value = !ap_no_value(zx_get(spec, "action"));
    attached = takes_value && i + 1 < zx_length(token)
                   ? zxv_units(token, i + 1, length - i - 1)
                   : zx_undefined();
    record_option(parser, ns, seen, spec, name, argv, at, attached);
    if (takes_value) {
      break;
    }
  }
  return 1;
}
