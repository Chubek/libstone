/**
 * @file mulib-udev.h
 * @brief Borrowed Linux kernel uevents, nonblocking netlink monitoring and
 * device lookup through sysfs and devfs. Define MULIB_IMPL_UDEV and the
 * dependency switches described in manual/mulib-udev.md.
 */
#ifndef MULIB_UDEV_H
#define MULIB_UDEV_H
#include "mulib-devfs.h"
#include "mulib-parsec.h"
#include "mulib-sysfs.h"
#include <stddef.h>
#ifdef __cplusplus
extern "C"
{
#endif
  enum
  {
    MULIB_UDEV_OK = 1,
    MULIB_UDEV_AGAIN = 0,
    MULIB_UDEV_INVALID = -1,
    MULIB_UDEV_LIMIT = -2,
    MULIB_UDEV_EIO = -3,
    MULIB_UDEV_ENOTSUP = -4,
    MULIB_UDEV_ESTATE = -5,
    /** Kernel receive queue overflowed. State must be reconciled. */
    MULIB_UDEV_LOST = -6
  };
  /** @brief Borrowed NUL-terminated property; key_length excludes '='. */
  typedef struct mulib_udev_property
  {
    const char *key, *value;
    size_t key_length;
  } mulib_udev_property_t;
  /** @brief Borrowed packet view. action is a span (not terminated); path is
   * terminated. */
  typedef struct mulib_udev_event
  {
    const char *action, *path;
    size_t action_length, count;
    mulib_udev_property_t properties[64];
  } mulib_udev_event_t;
  /** @brief Decode action@/path followed by NUL-separated KEY=value fields;
   * max 64, unique keys, optional trailing NUL padding. Output unchanged on
   * failure.
   */
  int mulib_udev_parse (const void *bytes, size_t length,
                        mulib_udev_event_t *out);
  /** @brief Borrow property value or NULL; packet must still be alive. */
  const char *mulib_udev_get (const mulib_udev_event_t *event,
                              const char *key);
  /** @brief Non-NUL-terminated slice into caller-owned input. */
  typedef struct mulib_udev_span
  {
    const char *data;
    size_t length;
  } mulib_udev_span;
  typedef struct mulib_udev_sysfs_property
  {
    mulib_udev_span key, value;
  } mulib_udev_sysfs_property;
  /** @brief Borrowed sysfs uevent properties. Do not outlive the input. */
  typedef struct mulib_udev_properties
  {
    size_t count;
    mulib_udev_sysfs_property entries[64];
  } mulib_udev_properties;
  /** @brief Parse sysfs uevent KEY=value lines. No mutation or allocation;
   * 65536-byte and 64-property bounds, unique keys, LF separators with an
   * optional final LF. Empty input is valid. Outputs unchanged on failure. */
  int mulib_udev_properties_parse (const char *bytes, size_t length,
                                    mulib_udev_properties *out);
  /** @brief Lookup a property by NUL-terminated key; 1 if present, 0 if
   * absent or invalid. Value is a borrowed span and can be empty. */
  int mulib_udev_properties_get (const mulib_udev_properties *properties,
                                 const char *key, mulib_udev_span *value);
  /** @brief Parse E:KEY=value records from a systemd-udevd database file;
   * other tagged records are ignored. Borrowed spans, 64-property and
   * 65536-byte limits, no decoding or I/O. Output unchanged on failure. */
  int mulib_udev_runtime_parse (const char *bytes, size_t length,
                                mulib_udev_properties *out);
  /** One raw tagged database line; value is borrowed and excludes tag and LF. */
  typedef struct mulib_udev_runtime_record
  {
    char tag;
    mulib_udev_span value;
  } mulib_udev_runtime_record;
  typedef struct mulib_udev_runtime_records
  {
    size_t count;
    mulib_udev_runtime_record entries[128];
  } mulib_udev_runtime_records;
  /** Parse all tagged lines, including unknown tags, without decoding.
   * Maximum 128 lines and 65536 bytes. Output unchanged on failure. */
  int mulib_udev_runtime_records_parse (const char *bytes, size_t length,
                                        mulib_udev_runtime_records *out);
  /** Read an explicitly supplied systemd device ID (c/b major:minor, n ifindex,
   * or +subsystem:sysname) and parse E: properties. IDs must be a single safe
   * path component. The buffer owns the returned spans. */
  mulib_vfs_result mulib_udev_runtime_read_id (
      const mulib_sysfs *runtime, const char *id, char *buffer,
      size_t capacity, size_t *length, mulib_udev_properties *out);
  /** Read an ID as raw tagged lines without property validation. */
  mulib_vfs_result mulib_udev_runtime_read_records_id (
      const mulib_sysfs *runtime, const char *id, char *buffer,
      size_t capacity, size_t *length, mulib_udev_runtime_records *out);
  /** @brief Read c<major>:<minor> or b<major>:<minor> from a sysfs-style
   * context rooted at /run/udev/data (or a fixture), then parse E: records.
   * Borrowed spans reference caller buffer; length is zero on failure. */
  mulib_vfs_result mulib_udev_runtime_read (
      const mulib_sysfs *runtime, const mulib_devfs_device *device,
      char *buffer, size_t capacity, size_t *length,
      mulib_udev_properties *out);
  /** @brief Read relative device's uevent file and parse borrowed properties.
   * Data/length follow mulib_sysfs_read; property output changes only on
   * success. The caller must keep buffer alive and unmodified. */
  mulib_vfs_result mulib_udev_read_properties (
      const mulib_sysfs *sys, const char *device, char *buffer,
      size_t capacity, size_t *length, mulib_udev_properties *out);
  /** @brief Optional exact AND predicates; NULL fields are wildcards.
   * action and sysname are compared to the header; the remaining fields to
   * event properties. property_key and property_value must both be set or
   * both NULL. No allocation or socket filtering. */
  typedef struct mulib_udev_filter
  {
    const char *action, *subsystem, *devtype, *sysname;
    const char *property_key, *property_value;
  } mulib_udev_filter;
  /** @brief 1 if matched, 0 if not, INVALID for malformed arguments. */
  int mulib_udev_match (const mulib_udev_event_t *event,
                        const mulib_udev_filter *filter);
  /** Bounded, caller-owned snapshot database, not the system udev database.
   * Does not read /run/udev/data. Zero-initialize; no pointers or allocations. */
  typedef struct mulib_udev_db_property
  {
    char key[64], value[256];
  } mulib_udev_db_property;
  typedef struct mulib_udev_db_record
  {
    char path[256];
    size_t count;
    mulib_udev_db_property properties[32];
  } mulib_udev_db_record;
  typedef struct mulib_udev_db
  {
    size_t count;
    mulib_udev_db_record records[32];
  } mulib_udev_db;
  /** Ordered AND predicates, followed by one property assignment. NULL
   * predicates are wildcards. Patterns support only '*' and '?'. property_key
   * and property_pattern must both be provided or both NULL. A missing
   * property never matches, including when property_not is set. Strings are
   * borrowed only during apply; assignment strings are literal. */
  typedef struct mulib_udev_rule
  {
    const char *action, *subsystem, *sysname;
    const char *property_key, *property_pattern;
    int property_not;
    const char *set_key, *set_value;
  } mulib_udev_rule;
  /** Apply up to 32 ordered rules and atomically replace the record for an
   * add/change event. A remove deletes it (including absent paths). Other
   * actions return INVALID. Rules run only when explicitly passed here; no
   * I/O, program execution or permission changes. LIMIT/INVALID leave DB unchanged.
   * Inputs must not alias db. Not thread-safe. */
  int mulib_udev_db_apply (mulib_udev_db *db, const mulib_udev_event_t *event,
                           const mulib_udev_rule *rules, size_t rule_count);
  /** Borrow a record/value until the next DB mutation, or NULL if absent. */
  const mulib_udev_db_record *mulib_udev_db_find (const mulib_udev_db *db,
                                                 const char *path);
  const char *mulib_udev_db_get (const mulib_udev_db_record *record,
                                 const char *key);
  /** Bounded udev-rules-file subset. Parsing is allocation-free and copies
   * text into caller-owned storage. Backslash immediately before LF/CRLF
   * continues a logical line; blank lines and lines whose first non-space byte
   * is '#' are ignored. Commas separate clauses. Values may be quoted with
   * double quotes; backslash escapes \\ \" \' \n \r \t \s \ (space) \, \# \/
   * and \xHH are decoded. Unquoted values end at an unescaped comma. An empty
   * logical line is ignored; a trailing comma or an unknown key/operator
   * combination is invalid. Source text is limited to
   * MULIB_UDEV_RULES_TEXT_MAX bytes and one logical line to
   * MULIB_UDEV_RULES_LINE_MAX bytes (including NUL). */
  enum
  {
    MULIB_UDEV_RULES_LINES_MAX = 32,
    MULIB_UDEV_RULES_CLAUSES_MAX = 8,
    MULIB_UDEV_RULES_ARG_CAP = 64,
    MULIB_UDEV_RULES_VALUE_CAP = 256,
    MULIB_UDEV_RULES_ENV_MAX = 32,
    MULIB_UDEV_RULES_TAG_MAX = 8,
    MULIB_UDEV_RULES_TAG_CAP = 64,
    MULIB_UDEV_RULES_SYMLINK_MAX = 8,
    MULIB_UDEV_RULES_TEXT_MAX = 65536,
    MULIB_UDEV_RULES_LINE_MAX = 4096
  };
  /** Supported keys. NONE is never produced by the parser. */
  typedef enum mulib_udev_rules_key
  {
    MULIB_UDEV_RULES_KEY_NONE = 0,
    MULIB_UDEV_RULES_KEY_KERNEL,
    MULIB_UDEV_RULES_KEY_SUBSYSTEM,
    MULIB_UDEV_RULES_KEY_DRIVER,
    MULIB_UDEV_RULES_KEY_ACTION,
    MULIB_UDEV_RULES_KEY_TAG,
    MULIB_UDEV_RULES_KEY_SYMLINK,
    MULIB_UDEV_RULES_KEY_NAME,
    MULIB_UDEV_RULES_KEY_ENV,
    MULIB_UDEV_RULES_KEY_ATTR,
    MULIB_UDEV_RULES_KEY_ATTRS,
    MULIB_UDEV_RULES_KEY_TEST,
    MULIB_UDEV_RULES_KEY_RUN,
    MULIB_UDEV_RULES_KEY_IMPORT,
    MULIB_UDEV_RULES_KEY_OWNER,
    MULIB_UDEV_RULES_KEY_GROUP,
    MULIB_UDEV_RULES_KEY_MODE,
    MULIB_UDEV_RULES_KEY_WAIT_FOR
  } mulib_udev_rules_key;
  /** Operators. MATCH/NOMATCH compare; SET/ADD/DEL/SET_FINAL assign. */
  typedef enum mulib_udev_rules_op
  {
    MULIB_UDEV_RULES_OP_MATCH = 0,     /**< == */
    MULIB_UDEV_RULES_OP_NOMATCH,       /**< != */
    MULIB_UDEV_RULES_OP_SET,           /**< = */
    MULIB_UDEV_RULES_OP_ADD,           /**< += */
    MULIB_UDEV_RULES_OP_DEL,           /**< -= */
    MULIB_UDEV_RULES_OP_SET_FINAL      /**< := */
  } mulib_udev_rules_op;
  typedef enum mulib_udev_rules_error_code
  {
    MULIB_UDEV_RULES_ERROR_NONE = 0,
    MULIB_UDEV_RULES_ERROR_SYNTAX,
    MULIB_UDEV_RULES_ERROR_KEY,
    MULIB_UDEV_RULES_ERROR_OPERATOR,
    MULIB_UDEV_RULES_ERROR_VALUE,
    MULIB_UDEV_RULES_ERROR_ESCAPE,
    MULIB_UDEV_RULES_ERROR_LIMIT
  } mulib_udev_rules_error_code;
  /** @brief One parsed key/operator/value clause. argument is used by ENV,
   * ATTR, ATTRS, TEST and IMPORT, and by optional RUN{...} braces; it is empty
   * otherwise. RUN without braces stores its program in value. */
  typedef struct mulib_udev_rules_clause
  {
    mulib_udev_rules_key key;
    mulib_udev_rules_op op;
    char argument[MULIB_UDEV_RULES_ARG_CAP];
    char value[MULIB_UDEV_RULES_VALUE_CAP];
  } mulib_udev_rules_clause;
  /** @brief One logical rule line with up to eight clauses. */
  typedef struct mulib_udev_rules_line
  {
    size_t count;
    mulib_udev_rules_clause clauses[MULIB_UDEV_RULES_CLAUSES_MAX];
  } mulib_udev_rules_line;
  /** @brief Parsed rules. Up to 32 non-comment logical lines. */
  typedef struct mulib_udev_rules
  {
    size_t count;
    mulib_udev_rules_line lines[MULIB_UDEV_RULES_LINES_MAX];
  } mulib_udev_rules;
  /** @brief 1-based logical-line number and byte column of a parse failure.
   * The line is the physical line where the logical line starts; the column
   * counts logical-line bytes after continuation removal. */
  typedef struct mulib_udev_rules_error
  {
    size_t line, column;
    mulib_udev_rules_error_code code;
  } mulib_udev_rules_error;
  /** @brief Parse rules-file text. Return OK, INVALID or LIMIT. Rules output
   * is unchanged on failure; error is cleared on success and filled on
   * failure when non-NULL. Embedded NUL, overlong logical lines and too many
   * lines/clauses are rejected. */
  int mulib_udev_rules_parse (const char *text, size_t length,
                              mulib_udev_rules *out,
                              mulib_udev_rules_error *error);
  /** @brief Borrowed device context for evaluation. Missing fields are NULL.
   * env entries seed ENV matching and assignments. */
  typedef struct mulib_udev_rules_variable
  {
    const char *key, *value;
  } mulib_udev_rules_variable;
  /** @brief ATTR/ATTRS/TEST callback. parent is 0 for ATTR and TEST, 1 for
   * ATTRS. Return positive when found, zero when absent and negative on error.
   * On a hit value must be NUL-terminated and length, when non-NULL, must not
   * exceed capacity-1. Trailing whitespace is removed before matching. */
  typedef int (*mulib_udev_rules_attr_fn) (void *user, int parent,
                                           const char *name, char *value,
                                           size_t capacity, size_t *length);
  typedef struct mulib_udev_rules_context
  {
    const char *sysname, *subsystem, *driver, *action;
    const mulib_udev_rules_variable *env;
    size_t env_count;
    mulib_udev_rules_attr_fn attr;
    void *user;
  } mulib_udev_rules_context;
  /** @brief Bounded evaluation result. ENV assignments are stored in env;
   * NAME, TAG and SYMLINK have dedicated fields. Nothing is executed. */
  typedef struct mulib_udev_rules_result
  {
    size_t env_count;
    mulib_udev_db_property env[MULIB_UDEV_RULES_ENV_MAX];
    size_t tag_count;
    char tags[MULIB_UDEV_RULES_TAG_MAX][MULIB_UDEV_RULES_TAG_CAP];
    size_t symlink_count;
    char symlinks[MULIB_UDEV_RULES_SYMLINK_MAX][MULIB_UDEV_RULES_VALUE_CAP];
    char name[MULIB_UDEV_RULES_VALUE_CAP];
    int name_set;
    size_t matched_lines, applied, inert;
  } mulib_udev_rules_result;
  /** Evaluate parsed rules against a device context. A line's match clauses
   * are all evaluated before any of that line's assignments are applied;
   * assignments in a non-matching line are skipped. ENV/TAG/SYMLINK/NAME are
   * accumulated. RUN, IMPORT, OWNER, GROUP, MODE and WAIT_FOR are parsed and
   * counted in inert but are never executed and never change permissions,
   * nodes or symlinks. Missing context values satisfy neither == nor !=,
   * except a value-less TEST{name}, which tests presence. Output is unchanged
   * on INVALID/LIMIT/EIO. A negative callback result returns EIO. */
  int mulib_udev_rules_eval (const mulib_udev_rules *rules,
                             const mulib_udev_rules_context *context,
                             mulib_udev_rules_result *out);
  /** Copy ENV properties and NAME into a DB record, and TAG/SYMLINK as
   * space-separated TAG and SYMLINK properties. record->path is untouched.
   * LIMIT/INVALID leave the record unchanged. */
  int mulib_udev_rules_store (const mulib_udev_rules_result *result,
                              mulib_udev_db_record *record);
  /** @brief Parse a present decimal SEQNUM into uint64; absent -> ENOENT,
   * invalid text -> EFORMAT, overflow -> ELIMIT. Output unchanged on error. */
  mulib_vfs_result mulib_udev_seqnum (const mulib_udev_event_t *event,
                                      uint64_t *value);
  /** @brief Visit a class entry and sysfs-relative path, both borrowed during
   * callback. Nonzero callback return stops enumeration with ECANCELED. */
  typedef int (*mulib_udev_visit) (void *user, const char *name,
                                   const char *sysfs_relative);
  /** @brief Enumerate immediate entries of class/<subsystem>, including
   * symlinks to device directories. Filesystem order, no atomic snapshot. */
  mulib_vfs_result mulib_udev_enumerate_class (
      const mulib_sysfs *sys, const char *subsystem, mulib_udev_visit visit,
      void *user);
  /** @brief Resolve DEVPATH under the configured sysfs root, without I/O.
   * Device helpers return mulib_vfs_result, including OK=0. */
  mulib_vfs_result mulib_udev_sysfs_path (const mulib_udev_event_t *event,
                                         const mulib_sysfs *sys, char *output,
                                         size_t capacity);
  /** @brief Read an attribute relative to the event's sysfs device path. */
  mulib_vfs_result mulib_udev_read_attr (const mulib_udev_event_t *event,
                                        const mulib_sysfs *sys,
                                        const char *attribute, char *output,
                                        size_t capacity, size_t *length);
  /** @brief Resolve DEVNAME under the configured devfs root, without I/O.
   * Missing DEVNAME returns ENOENT. */
  mulib_vfs_result mulib_udev_devnode_path (const mulib_udev_event_t *event,
                                           const mulib_devfs *dev,
                                           char *output, size_t capacity);
  /** @brief Match DEVNAME against the current sysfs dev attribute and any
   * event MAJOR/MINOR and SUBSYSTEM. EFORMAT means malformed metadata or
   * conflicting identity. Output changes only on success. */
  mulib_vfs_result mulib_udev_device_info (const mulib_udev_event_t *event,
                                          const mulib_sysfs *sys,
                                          const mulib_devfs *dev,
                                          mulib_devfs_device *out);
  /** @brief Verify the current device as above and open it read-only,
   * nonblocking and close-on-exec. The caller owns *fd on success. */
  mulib_vfs_result mulib_udev_open_device (const mulib_udev_event_t *event,
                                          const mulib_sysfs *sys,
                                          const mulib_devfs *dev, int *fd);
  /** @brief Owned socket; initialize and never copy. */
  typedef struct mulib_udev_monitor
  {
    int fd;
  } mulib_udev_monitor_t;
#define MULIB_UDEV_MONITOR_INIT { -1 }
  /** @brief Subscribe to kernel multicast group 1, nonblocking/close-on-exec.
   */
  int mulib_udev_monitor_open (mulib_udev_monitor_t *monitor);
  /** @brief Close/reset, idempotently. */
  int mulib_udev_monitor_close (mulib_udev_monitor_t *monitor);
  /** @brief Set SO_RCVBUF; kernel may round/double the requested size.
   * Does not suppress ENOBUFS. */
  int mulib_udev_monitor_set_receive_buffer (const mulib_udev_monitor_t *monitor,
                                             int bytes);
  /** @brief Receive into caller storage; reject non-kernel senders/truncated
   * packets. Event borrows buffer on OK. AGAIN means no packet; LOST reports
   * ENOBUFS and requires state reconciliation. Length is zero on failure.
   */
  int mulib_udev_monitor_read (const mulib_udev_monitor_t *monitor,
                               void *buffer, size_t capacity, size_t *length,
                               mulib_udev_event_t *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_UDEV) && !defined(MULIB_UDEV_IMPLEMENTED)
#define MULIB_UDEV_IMPLEMENTED
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#ifdef __linux__
#include <linux/netlink.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
#ifdef __cplusplus
extern "C"
{
#endif
  static int
  mulib_udev_match_ (const mulib_parsec_parser_t *p, const char *s, size_t n)
  {
    mulib_parsec_result_t r;
    int ok = mulib_parsec_run (p, s, n, NULL, &r);
    mulib_parsec_result_free (&r);
    return ok == 1;
  }
  const char *
  mulib_udev_get (const mulib_udev_event_t *e, const char *key)
  {
    size_t n;
    if (!e || !key
        || e->count > sizeof (e->properties) / sizeof (e->properties[0]))
      return NULL;
    n = strlen (key);
    for (size_t i = 0; i < e->count; ++i)
      if (e->properties[i].key_length == n
          && !memcmp (e->properties[i].key, key, n))
        return e->properties[i].value;
    return NULL;
  }
  static int
  mulib_udev_key_byte_ (unsigned char c)
  {
    return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
  }
  static int
  mulib_udev_db_key_ (const char *key, size_t n)
  {
    if (!key || !n || n >= 64)
      return 0;
    for (size_t i = 0; i < n; ++i)
      if (!mulib_udev_key_byte_ ((unsigned char)key[i]))
        return 0;
    return 1;
  }
  const mulib_udev_db_record *
  mulib_udev_db_find (const mulib_udev_db *db, const char *path)
  {
    if (!db || !path || db->count > 32)
      return NULL;
    for (size_t i = 0; i < db->count; ++i)
      if (!strcmp (db->records[i].path, path))
        return &db->records[i];
    return NULL;
  }
  const char *
  mulib_udev_db_get (const mulib_udev_db_record *record, const char *key)
  {
    if (!record || !key || record->count > 32)
      return NULL;
    for (size_t i = 0; i < record->count; ++i)
      if (!strcmp (record->properties[i].key, key))
        return record->properties[i].value;
    return NULL;
  }
  /* Iterative wildcard matcher, bounded input lengths and no recursion. */
  static int
  mulib_udev_glob_ (const char *pattern, const char *text)
  {
    const char *star = NULL, *retry = NULL;
    while (*text)
      {
        if (*pattern == '?' || *pattern == *text)
          { ++pattern; ++text; }
        else if (*pattern == '*')
          { star = pattern++; retry = text; }
        else if (star)
          { pattern = star + 1; text = ++retry; }
        else
          return 0;
      }
    while (*pattern == '*')
      ++pattern;
    return !*pattern;
  }
  static int
  mulib_udev_db_set_ (mulib_udev_db_record *record, const char *key,
                      size_t key_length, const char *value)
  {
    size_t i, n;
    if (!mulib_udev_db_key_ (key, key_length) || !value)
      return MULIB_UDEV_INVALID;
    n = strlen (value);
    if (n >= sizeof (record->properties[0].value))
      return MULIB_UDEV_LIMIT;
    for (i = 0; i < record->count; ++i)
      if (strlen (record->properties[i].key) == key_length
          && !memcmp (record->properties[i].key, key, key_length))
        break;
    if (i == 32)
      return MULIB_UDEV_LIMIT;
    if (i == record->count)
      ++record->count;
    memcpy (record->properties[i].key, key, key_length);
    record->properties[i].key[key_length] = 0;
    memcpy (record->properties[i].value, value, n + 1);
    return MULIB_UDEV_OK;
  }
  int
  mulib_udev_db_apply (mulib_udev_db *db, const mulib_udev_event_t *event,
                       const mulib_udev_rule *rules, size_t rule_count)
  {
    mulib_udev_db_record record;
    size_t slot, path_length;
    char action[33];
    int remove, rc;
    if (!db || db->count > 32 || !event || !event->path
        || event->path[0] != '/' || !event->action || !event->action_length
        || event->action_length > 32 || event->count > 64
        || (rule_count && !rules))
      return MULIB_UDEV_INVALID;
    if (rule_count > 32)
      return MULIB_UDEV_LIMIT;
    path_length = strlen (event->path);
    if (path_length >= sizeof (record.path))
      return MULIB_UDEV_LIMIT;
    memcpy (action, event->action, event->action_length);
    action[event->action_length] = 0;
    remove = !strcmp (action, "remove");
    if (!remove && strcmp (action, "add") && strcmp (action, "change"))
      return MULIB_UDEV_INVALID;
    for (size_t i = 0; i < rule_count; ++i)
      {
        const mulib_udev_rule *r = &rules[i];
        if (!!r->property_key != !!r->property_pattern || !r->set_key
            || !r->set_value || (r->property_not != 0 && r->property_not != 1)
            || !mulib_udev_db_key_ (r->set_key, strlen (r->set_key))
            || (r->property_key
                && !mulib_udev_db_key_ (r->property_key, strlen (r->property_key))))
          return MULIB_UDEV_INVALID;
        if (strlen (r->set_value) >= 256
            || (r->action && strlen (r->action) >= 256)
            || (r->subsystem && strlen (r->subsystem) >= 256)
            || (r->sysname && strlen (r->sysname) >= 256)
            || (r->property_pattern && strlen (r->property_pattern) >= 256))
          return MULIB_UDEV_LIMIT;
      }
    for (slot = 0; slot < db->count; ++slot)
      if (!strcmp (db->records[slot].path, event->path))
        break;
    if (remove)
      {
        if (slot < db->count)
          {
            if (slot + 1 < db->count)
              memmove (&db->records[slot], &db->records[slot + 1],
                       (db->count - slot - 1) * sizeof (db->records[0]));
            --db->count;
          }
        return MULIB_UDEV_OK;
      }
    if (slot == 32)
      return MULIB_UDEV_LIMIT;
    memset (&record, 0, sizeof (record));
    memcpy (record.path, event->path, path_length + 1);
    for (size_t i = 0; i < event->count; ++i)
      {
        rc = mulib_udev_db_set_ (&record, event->properties[i].key,
                                 event->properties[i].key_length,
                                 event->properties[i].value);
        if (rc != MULIB_UDEV_OK)
          return rc;
      }
    for (size_t i = 0; i < rule_count; ++i)
      {
        const mulib_udev_rule *r = &rules[i];
        const char *subsystem = mulib_udev_db_get (&record, "SUBSYSTEM");
        const char *name = strrchr (record.path, '/') + 1;
        const char *value = r->property_key
                                ? mulib_udev_db_get (&record, r->property_key)
                                : NULL;
        if ((r->action && !mulib_udev_glob_ (r->action, action))
            || (r->subsystem && (!subsystem || !mulib_udev_glob_ (r->subsystem, subsystem)))
            || (r->sysname && !mulib_udev_glob_ (r->sysname, name))
            || (r->property_key
                && (!value || (mulib_udev_glob_ (r->property_pattern, value)
                               == r->property_not))))
          continue;
        rc = mulib_udev_db_set_ (&record, r->set_key, strlen (r->set_key),
                                 r->set_value);
        if (rc != MULIB_UDEV_OK)
          return rc;
      }
    db->records[slot] = record;
    if (slot == db->count)
      ++db->count;
    return MULIB_UDEV_OK;
  }
  static int
  mulib_udev_rules_space_ (unsigned char c)
  {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v'
           || c == '\f';
  }
  static int
  mulib_udev_rules_name_byte_ (unsigned char c)
  {
    return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
  }
  static int
  mulib_udev_rules_word_ (const char *text, size_t length, const char *word)
  {
    size_t n = strlen (word);
    return length == n && !memcmp (text, word, n);
  }
  static int
  mulib_udev_rules_fail_ (mulib_udev_rules_error *error, size_t line,
                          size_t column, mulib_udev_rules_error_code code)
  {
    if (error)
      {
        error->line = line ? line : 1;
        error->column = column ? column : 1;
        error->code = code;
      }
    return code == MULIB_UDEV_RULES_ERROR_LIMIT ? MULIB_UDEV_LIMIT
                                                : MULIB_UDEV_INVALID;
  }
  static int
  mulib_udev_rules_key_name_ (const char *name, size_t length,
                              mulib_udev_rules_key *key, int *argument)
  {
    *argument = 0;
    if (mulib_udev_rules_word_ (name, length, "KERNEL"))
      *key = MULIB_UDEV_RULES_KEY_KERNEL;
    else if (mulib_udev_rules_word_ (name, length, "SUBSYSTEM"))
      *key = MULIB_UDEV_RULES_KEY_SUBSYSTEM;
    else if (mulib_udev_rules_word_ (name, length, "DRIVER"))
      *key = MULIB_UDEV_RULES_KEY_DRIVER;
    else if (mulib_udev_rules_word_ (name, length, "ACTION"))
      *key = MULIB_UDEV_RULES_KEY_ACTION;
    else if (mulib_udev_rules_word_ (name, length, "TAG"))
      *key = MULIB_UDEV_RULES_KEY_TAG;
    else if (mulib_udev_rules_word_ (name, length, "SYMLINK"))
      *key = MULIB_UDEV_RULES_KEY_SYMLINK;
    else if (mulib_udev_rules_word_ (name, length, "NAME"))
      *key = MULIB_UDEV_RULES_KEY_NAME;
    else if (mulib_udev_rules_word_ (name, length, "OWNER"))
      *key = MULIB_UDEV_RULES_KEY_OWNER;
    else if (mulib_udev_rules_word_ (name, length, "GROUP"))
      *key = MULIB_UDEV_RULES_KEY_GROUP;
    else if (mulib_udev_rules_word_ (name, length, "MODE"))
      *key = MULIB_UDEV_RULES_KEY_MODE;
    else if (mulib_udev_rules_word_ (name, length, "WAIT_FOR"))
      *key = MULIB_UDEV_RULES_KEY_WAIT_FOR;
    else if (mulib_udev_rules_word_ (name, length, "ENV"))
      { *key = MULIB_UDEV_RULES_KEY_ENV; *argument = 1; }
    else if (mulib_udev_rules_word_ (name, length, "ATTR"))
      { *key = MULIB_UDEV_RULES_KEY_ATTR; *argument = 1; }
    else if (mulib_udev_rules_word_ (name, length, "ATTRS"))
      { *key = MULIB_UDEV_RULES_KEY_ATTRS; *argument = 1; }
    else if (mulib_udev_rules_word_ (name, length, "TEST"))
      { *key = MULIB_UDEV_RULES_KEY_TEST; *argument = 1; }
    else if (mulib_udev_rules_word_ (name, length, "RUN"))
      { *key = MULIB_UDEV_RULES_KEY_RUN; *argument = 2; }
    else if (mulib_udev_rules_word_ (name, length, "IMPORT"))
      { *key = MULIB_UDEV_RULES_KEY_IMPORT; *argument = 1; }
    else
      return 0;
    return 1;
  }
  /* 0: no argument accepted; 1: required braced argument; 2: optional. */
  static int
  mulib_udev_rules_argument_mode_ (mulib_udev_rules_key key)
  {
    if (key == MULIB_UDEV_RULES_KEY_ENV || key == MULIB_UDEV_RULES_KEY_ATTR
        || key == MULIB_UDEV_RULES_KEY_ATTRS
        || key == MULIB_UDEV_RULES_KEY_TEST
        || key == MULIB_UDEV_RULES_KEY_IMPORT)
      return 1;
    if (key == MULIB_UDEV_RULES_KEY_RUN)
      return 2;
    return 0;
  }
  static int
  mulib_udev_rules_op_valid_ (mulib_udev_rules_key key,
                              mulib_udev_rules_op op)
  {
    switch (key)
      {
      case MULIB_UDEV_RULES_KEY_KERNEL:
      case MULIB_UDEV_RULES_KEY_SUBSYSTEM:
      case MULIB_UDEV_RULES_KEY_DRIVER:
      case MULIB_UDEV_RULES_KEY_ACTION:
      case MULIB_UDEV_RULES_KEY_ATTR:
      case MULIB_UDEV_RULES_KEY_ATTRS:
      case MULIB_UDEV_RULES_KEY_TEST:
        return op == MULIB_UDEV_RULES_OP_MATCH
               || op == MULIB_UDEV_RULES_OP_NOMATCH;
      case MULIB_UDEV_RULES_KEY_ENV:
        return op == MULIB_UDEV_RULES_OP_MATCH
               || op == MULIB_UDEV_RULES_OP_NOMATCH
               || op == MULIB_UDEV_RULES_OP_SET
               || op == MULIB_UDEV_RULES_OP_ADD
               || op == MULIB_UDEV_RULES_OP_DEL
               || op == MULIB_UDEV_RULES_OP_SET_FINAL;
      case MULIB_UDEV_RULES_KEY_TAG:
        return op == MULIB_UDEV_RULES_OP_MATCH
               || op == MULIB_UDEV_RULES_OP_NOMATCH
               || op == MULIB_UDEV_RULES_OP_ADD
               || op == MULIB_UDEV_RULES_OP_DEL;
      case MULIB_UDEV_RULES_KEY_SYMLINK:
        return op == MULIB_UDEV_RULES_OP_SET
               || op == MULIB_UDEV_RULES_OP_ADD
               || op == MULIB_UDEV_RULES_OP_DEL
               || op == MULIB_UDEV_RULES_OP_SET_FINAL;
      case MULIB_UDEV_RULES_KEY_NAME:
        return op == MULIB_UDEV_RULES_OP_SET
               || op == MULIB_UDEV_RULES_OP_SET_FINAL;
      case MULIB_UDEV_RULES_KEY_RUN:
        return op == MULIB_UDEV_RULES_OP_SET
               || op == MULIB_UDEV_RULES_OP_ADD;
      case MULIB_UDEV_RULES_KEY_IMPORT:
      case MULIB_UDEV_RULES_KEY_OWNER:
      case MULIB_UDEV_RULES_KEY_GROUP:
      case MULIB_UDEV_RULES_KEY_MODE:
      case MULIB_UDEV_RULES_KEY_WAIT_FOR:
        return op == MULIB_UDEV_RULES_OP_SET;
      default:
        return 0;
      }
  }
  static int
  mulib_udev_rules_hex_ (unsigned char c)
  {
    if (c >= '0' && c <= '9')
      return c - '0';
    if (c >= 'a' && c <= 'f')
      return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
      return c - 'A' + 10;
    return -1;
  }
  static int
  mulib_udev_rules_next_ (const char *text, size_t length, size_t *index,
                          char *out, size_t line, size_t column,
                          mulib_udev_rules_error *error)
  {
    unsigned char c;
    if (*index >= length)
      return mulib_udev_rules_fail_ (error, line, column,
                                     MULIB_UDEV_RULES_ERROR_SYNTAX);
    c = (unsigned char)text[*index];
    if (c != '\\')
      {
        *out = (char)c;
        ++*index;
        return MULIB_UDEV_OK;
      }
    ++*index;
    if (*index >= length)
      return mulib_udev_rules_fail_ (error, line, column,
                                     MULIB_UDEV_RULES_ERROR_ESCAPE);
    c = (unsigned char)text[*index];
    if (c == 'x')
      {
        int hi, lo;
        if (*index + 2 >= length)
          return mulib_udev_rules_fail_ (error, line, column,
                                         MULIB_UDEV_RULES_ERROR_ESCAPE);
        hi = mulib_udev_rules_hex_ ((unsigned char)text[*index + 1]);
        lo = mulib_udev_rules_hex_ ((unsigned char)text[*index + 2]);
        if (hi < 0 || lo < 0 || (hi | lo) == 0)
          return mulib_udev_rules_fail_ (error, line, column,
                                         MULIB_UDEV_RULES_ERROR_ESCAPE);
        *out = (char)((hi << 4) | lo);
        *index += 3;
        return MULIB_UDEV_OK;
      }
    switch (c)
      {
      case '\\': *out = '\\'; break;
      case '"': *out = '"'; break;
      case '\'': *out = '\''; break;
      case 'n': *out = '\n'; break;
      case 'r': *out = '\r'; break;
      case 't': *out = '\t'; break;
      case 's': *out = ' '; break;
      case ' ': *out = ' '; break;
      case ',': *out = ','; break;
      case '#': *out = '#'; break;
      case '/': *out = '/'; break;
      default:
        return mulib_udev_rules_fail_ (error, line, column,
                                       MULIB_UDEV_RULES_ERROR_ESCAPE);
      }
    ++*index;
    return MULIB_UDEV_OK;
  }
  static int
  mulib_udev_rules_argument_ (const char *text, size_t length, size_t *index,
                              char *out, size_t capacity, size_t line,
                              mulib_udev_rules_error *error)
  {
    size_t used = 0, start, end;
    while (*index < length && text[*index] != '}')
      {
        char c;
        int rc = mulib_udev_rules_next_ (text, length, index, &c, line,
                                         *index + 1, error);
        if (rc != MULIB_UDEV_OK)
          return rc;
        if (used + 1 >= capacity)
          return mulib_udev_rules_fail_ (error, line, *index + 1,
                                         MULIB_UDEV_RULES_ERROR_LIMIT);
        out[used++] = c;
      }
    if (*index >= length)
      return mulib_udev_rules_fail_ (error, line, *index + 1,
                                     MULIB_UDEV_RULES_ERROR_SYNTAX);
    out[used] = 0;
    ++*index;
    start = 0;
    end = used;
    while (start < end && mulib_udev_rules_space_ ((unsigned char)out[start]))
      ++start;
    while (end > start && mulib_udev_rules_space_ ((unsigned char)out[end - 1]))
      --end;
    if (start)
      memmove (out, out + start, end - start);
    out[end - start] = 0;
    return MULIB_UDEV_OK;
  }
  static int
  mulib_udev_rules_value_ (const char *text, size_t length, size_t *index,
                           char *out, size_t capacity, size_t line,
                           mulib_udev_rules_error *error)
  {
    size_t used = 0;
    int quoted = 0;
    if (*index < length && text[*index] == '"')
      {
        quoted = 1;
        ++*index;
      }
    for (;;)
      {
        char c;
        int rc;
        if (*index >= length)
          {
            if (quoted)
              return mulib_udev_rules_fail_ (error, line, *index + 1,
                                             MULIB_UDEV_RULES_ERROR_VALUE);
            break;
          }
        if (quoted)
          {
            if (text[*index] == '"')
              {
                ++*index;
                break;
              }
          }
        else if (text[*index] == ',')
          break;
        rc = mulib_udev_rules_next_ (text, length, index, &c, line,
                                     *index + 1, error);
        if (rc != MULIB_UDEV_OK)
          return rc;
        if (used + 1 >= capacity)
          return mulib_udev_rules_fail_ (error, line, *index + 1,
                                         MULIB_UDEV_RULES_ERROR_LIMIT);
        out[used++] = c;
      }
    if (!quoted)
      while (used && mulib_udev_rules_space_ ((unsigned char)out[used - 1]))
        --used;
    out[used] = 0;
    if (quoted)
      {
        size_t next = *index;
        while (next < length
               && mulib_udev_rules_space_ ((unsigned char)text[next]))
          ++next;
        if (next < length && text[next] != ',')
          return mulib_udev_rules_fail_ (error, line, next + 1,
                                         MULIB_UDEV_RULES_ERROR_VALUE);
        *index = next;
      }
    return MULIB_UDEV_OK;
  }
  static int
  mulib_udev_rules_op_ (const char *text, size_t length, size_t *index,
                        mulib_udev_rules_op *op)
  {
    size_t i = *index;
    if (i + 1 < length)
      {
        if (text[i] == '=' && text[i + 1] == '=')
          { *op = MULIB_UDEV_RULES_OP_MATCH; *index += 2; return 1; }
        if (text[i] == '!' && text[i + 1] == '=')
          { *op = MULIB_UDEV_RULES_OP_NOMATCH; *index += 2; return 1; }
        if (text[i] == '+' && text[i + 1] == '=')
          { *op = MULIB_UDEV_RULES_OP_ADD; *index += 2; return 1; }
        if (text[i] == '-' && text[i + 1] == '=')
          { *op = MULIB_UDEV_RULES_OP_DEL; *index += 2; return 1; }
        if (text[i] == ':' && text[i + 1] == '=')
          { *op = MULIB_UDEV_RULES_OP_SET_FINAL; *index += 2; return 1; }
      }
    if (i < length && text[i] == '=')
      {
        *op = MULIB_UDEV_RULES_OP_SET;
        ++*index;
        return 1;
      }
    return 0;
  }
  static int
  mulib_udev_rules_line_parse_ (const char *text, size_t length, size_t line,
                                mulib_udev_rules_line *out,
                                mulib_udev_rules_error *error)
  {
    mulib_udev_rules_line result;
    size_t index = 0;
    memset (&result, 0, sizeof (result));
    for (;;)
      {
        size_t key_start, key_length;
        mulib_udev_rules_key key;
        mulib_udev_rules_clause *clause;
        int argument, rc;
        while (index < length
               && mulib_udev_rules_space_ ((unsigned char)text[index]))
          ++index;
        if (index >= length)
          break;
        if (result.count == MULIB_UDEV_RULES_CLAUSES_MAX)
          return mulib_udev_rules_fail_ (error, line, index + 1,
                                         MULIB_UDEV_RULES_ERROR_LIMIT);
        clause = &result.clauses[result.count];
        memset (clause, 0, sizeof (*clause));
        key_start = index;
        if ((unsigned char)text[index] < 'A'
            || (unsigned char)text[index] > 'Z')
          return mulib_udev_rules_fail_ (error, line, index + 1,
                                         MULIB_UDEV_RULES_ERROR_KEY);
        ++index;
        while (index < length
               && mulib_udev_rules_name_byte_ ((unsigned char)text[index]))
          ++index;
        key_length = index - key_start;
        if (!mulib_udev_rules_key_name_ (text + key_start, key_length, &key,
                                         &argument))
          return mulib_udev_rules_fail_ (error, line, key_start + 1,
                                         MULIB_UDEV_RULES_ERROR_KEY);
        if (argument == 1
            || (argument == 2 && index < length && text[index] == '{'))
          {
            if (index >= length || text[index] != '{')
              return mulib_udev_rules_fail_ (error, line, index + 1,
                                             MULIB_UDEV_RULES_ERROR_KEY);
            ++index;
            rc = mulib_udev_rules_argument_ (text, length, &index,
                                             clause->argument,
                                             sizeof (clause->argument), line,
                                             error);
            if (rc != MULIB_UDEV_OK)
              return rc;
            if (!clause->argument[0])
              return mulib_udev_rules_fail_ (error, line, key_start + 1,
                                             MULIB_UDEV_RULES_ERROR_KEY);
          }
        else if (index < length && text[index] == '{')
          return mulib_udev_rules_fail_ (error, line, index + 1,
                                         MULIB_UDEV_RULES_ERROR_KEY);
        while (index < length
               && mulib_udev_rules_space_ ((unsigned char)text[index]))
          ++index;
        if (!mulib_udev_rules_op_ (text, length, &index, &clause->op))
          return mulib_udev_rules_fail_ (error, line, index + 1,
                                         MULIB_UDEV_RULES_ERROR_OPERATOR);
        clause->key = key;
        if (!mulib_udev_rules_op_valid_ (key, clause->op))
          return mulib_udev_rules_fail_ (error, line, index + 1,
                                         MULIB_UDEV_RULES_ERROR_OPERATOR);
        while (index < length
               && mulib_udev_rules_space_ ((unsigned char)text[index]))
          ++index;
        rc = mulib_udev_rules_value_ (text, length, &index, clause->value,
                                      sizeof (clause->value), line, error);
        if (rc != MULIB_UDEV_OK)
          return rc;
        ++result.count;
        if (index < length && text[index] == ',')
          {
            size_t next = index + 1;
            while (next < length
                   && mulib_udev_rules_space_ ((unsigned char)text[next]))
              ++next;
            if (next >= length)
              return mulib_udev_rules_fail_ (error, line, index + 1,
                                             MULIB_UDEV_RULES_ERROR_SYNTAX);
            index = next;
            continue;
          }
        if (index < length)
          return mulib_udev_rules_fail_ (error, line, index + 1,
                                         MULIB_UDEV_RULES_ERROR_SYNTAX);
        break;
      }
    if (!result.count)
      return mulib_udev_rules_fail_ (error, line, 1,
                                     MULIB_UDEV_RULES_ERROR_SYNTAX);
    *out = result;
    return MULIB_UDEV_OK;
  }
  int
  mulib_udev_rules_parse (const char *text, size_t length,
                          mulib_udev_rules *out,
                          mulib_udev_rules_error *error)
  {
    mulib_udev_rules result;
    char line[MULIB_UDEV_RULES_LINE_MAX];
    size_t position = 0, physical = 1;
    if (error)
      {
        error->line = 0;
        error->column = 0;
        error->code = MULIB_UDEV_RULES_ERROR_NONE;
      }
    if (!out || (!text && length))
      return MULIB_UDEV_INVALID;
    if (length > MULIB_UDEV_RULES_TEXT_MAX)
      return mulib_udev_rules_fail_ (error, 1, 1,
                                     MULIB_UDEV_RULES_ERROR_LIMIT);
    memset (&result, 0, sizeof (result));
    while (position < length)
      {
        size_t line_start = physical, used = 0;
        while (position < length)
          {
            unsigned char c = (unsigned char)text[position];
            if (c == '\\' && position + 1 < length
                && text[position + 1] == '\n')
              {
                position += 2;
                ++physical;
                continue;
              }
            if (c == '\\' && position + 2 < length
                && text[position + 1] == '\r' && text[position + 2] == '\n')
              {
                position += 3;
                ++physical;
                continue;
              }
            if (c == '\n')
              {
                ++position;
                ++physical;
                break;
              }
            if (c == '\r' && position + 1 < length
                && text[position + 1] == '\n')
              {
                position += 2;
                ++physical;
                break;
              }
            if (!c)
              return mulib_udev_rules_fail_ (error, physical, used + 1,
                                             MULIB_UDEV_RULES_ERROR_SYNTAX);
            if (used + 1 >= sizeof (line))
              return mulib_udev_rules_fail_ (error, line_start, used + 1,
                                             MULIB_UDEV_RULES_ERROR_LIMIT);
            line[used++] = (char)c;
            ++position;
          }
        line[used] = 0;
        {
          size_t first = 0;
          int rc;
          while (first < used
                 && mulib_udev_rules_space_ ((unsigned char)line[first]))
            ++first;
          if (first == used || line[first] == '#')
            continue;
          if (result.count == MULIB_UDEV_RULES_LINES_MAX)
            return mulib_udev_rules_fail_ (error, line_start, first + 1,
                                           MULIB_UDEV_RULES_ERROR_LIMIT);
          rc = mulib_udev_rules_line_parse_ (
              line, used, line_start, &result.lines[result.count], error);
          if (rc != MULIB_UDEV_OK)
            return rc;
          ++result.count;
        }
      }
    *out = result;
    if (error)
      {
        error->line = 0;
        error->column = 0;
        error->code = MULIB_UDEV_RULES_ERROR_NONE;
      }
    return MULIB_UDEV_OK;
  }
  typedef struct mulib_udev_rules_state_
  {
    mulib_udev_rules_result result;
    unsigned char env_final[MULIB_UDEV_RULES_ENV_MAX];
    int name_final, symlink_final;
  } mulib_udev_rules_state_;
  static size_t
  mulib_udev_rules_env_find_ (const mulib_udev_rules_state_ *state,
                              const char *key)
  {
    for (size_t i = 0; i < state->result.env_count; ++i)
      if (!strcmp (state->result.env[i].key, key))
        return i;
    return state->result.env_count;
  }
  static int
  mulib_udev_rules_env_put_ (mulib_udev_rules_state_ *state, const char *key,
                             const char *value, int final)
  {
    size_t i = mulib_udev_rules_env_find_ (state, key);
    size_t n = strlen (value), m = strlen (key);
    if (!mulib_udev_db_key_ (key, m))
      return MULIB_UDEV_INVALID;
    if (n >= sizeof (state->result.env[0].value))
      return MULIB_UDEV_LIMIT;
    if (i == state->result.env_count)
      {
        if (state->result.env_count == MULIB_UDEV_RULES_ENV_MAX)
          return MULIB_UDEV_LIMIT;
        memcpy (state->result.env[i].key, key, m + 1);
        ++state->result.env_count;
      }
    else if (state->env_final[i])
      return MULIB_UDEV_OK;
    memcpy (state->result.env[i].value, value, n + 1);
    if (final)
      state->env_final[i] = 1;
    return MULIB_UDEV_OK;
  }
  static int
  mulib_udev_rules_env_add_ (mulib_udev_rules_state_ *state, const char *key,
                             const char *value)
  {
    size_t i = mulib_udev_rules_env_find_ (state, key);
    size_t existing, added = strlen (value);
    if (i == state->result.env_count)
      return mulib_udev_rules_env_put_ (state, key, value, 0);
    if (state->env_final[i] || !added)
      return MULIB_UDEV_OK;
    existing = strlen (state->result.env[i].value);
    if (existing + (existing ? 1 : 0) + added
        >= sizeof (state->result.env[i].value))
      return MULIB_UDEV_LIMIT;
    if (existing)
      state->result.env[i].value[existing++] = ' ';
    memcpy (state->result.env[i].value + existing, value, added + 1);
    return MULIB_UDEV_OK;
  }
  static void
  mulib_udev_rules_words_remove_ (char *text, const char *word)
  {
    size_t length = strlen (text), word_length = strlen (word);
    size_t read = 0, write = 0;
    int first = 1;
    if (!word_length)
      return;
    while (read < length)
      {
        size_t start, token_length;
        while (read < length && text[read] == ' ')
          ++read;
        start = read;
        while (read < length && text[read] != ' ')
          ++read;
        token_length = read - start;
        if (!token_length)
          break;
        if (token_length == word_length
            && !memcmp (text + start, word, word_length))
          continue;
        if (!first)
          text[write++] = ' ';
        memmove (text + write, text + start, token_length);
        write += token_length;
        first = 0;
      }
    text[write] = 0;
  }
  static size_t
  mulib_udev_rules_tag_find_ (const mulib_udev_rules_state_ *state,
                              const char *tag)
  {
    for (size_t i = 0; i < state->result.tag_count; ++i)
      if (!strcmp (state->result.tags[i], tag))
        return i;
    return state->result.tag_count;
  }
  static int
  mulib_udev_rules_tag_add_ (mulib_udev_rules_state_ *state, const char *tag)
  {
    size_t i = mulib_udev_rules_tag_find_ (state, tag);
    size_t n = strlen (tag);
    if (i < state->result.tag_count)
      return MULIB_UDEV_OK;
    if (!n)
      return MULIB_UDEV_INVALID;
    if (n >= MULIB_UDEV_RULES_TAG_CAP
        || state->result.tag_count == MULIB_UDEV_RULES_TAG_MAX)
      return MULIB_UDEV_LIMIT;
    memcpy (state->result.tags[state->result.tag_count], tag, n + 1);
    ++state->result.tag_count;
    return MULIB_UDEV_OK;
  }
  static void
  mulib_udev_rules_tag_remove_ (mulib_udev_rules_state_ *state,
                                const char *tag)
  {
    size_t i = mulib_udev_rules_tag_find_ (state, tag);
    if (i == state->result.tag_count)
      return;
    if (i + 1 < state->result.tag_count)
      memmove (&state->result.tags[i], &state->result.tags[i + 1],
               (state->result.tag_count - i - 1)
                   * sizeof (state->result.tags[0]));
    --state->result.tag_count;
  }
  static size_t
  mulib_udev_rules_symlink_find_ (const mulib_udev_rules_state_ *state,
                                  const char *target)
  {
    for (size_t i = 0; i < state->result.symlink_count; ++i)
      if (!strcmp (state->result.symlinks[i], target))
        return i;
    return state->result.symlink_count;
  }
  static int
  mulib_udev_rules_symlink_add_ (mulib_udev_rules_state_ *state,
                                 const char *target)
  {
    size_t i = mulib_udev_rules_symlink_find_ (state, target);
    size_t n = strlen (target);
    if (i < state->result.symlink_count)
      return MULIB_UDEV_OK;
    if (!n)
      return MULIB_UDEV_INVALID;
    if (n >= sizeof (state->result.symlinks[0])
        || state->result.symlink_count == MULIB_UDEV_RULES_SYMLINK_MAX)
      return MULIB_UDEV_LIMIT;
    memcpy (state->result.symlinks[state->result.symlink_count], target,
            n + 1);
    ++state->result.symlink_count;
    return MULIB_UDEV_OK;
  }
  static void
  mulib_udev_rules_symlink_remove_ (mulib_udev_rules_state_ *state,
                                    const char *target)
  {
    size_t i = mulib_udev_rules_symlink_find_ (state, target);
    if (i == state->result.symlink_count)
      return;
    if (i + 1 < state->result.symlink_count)
      memmove (&state->result.symlinks[i], &state->result.symlinks[i + 1],
               (state->result.symlink_count - i - 1)
                   * sizeof (state->result.symlinks[0]));
    --state->result.symlink_count;
  }
  static int
  mulib_udev_rules_apply_ (mulib_udev_rules_state_ *state,
                           const mulib_udev_rules_clause *clause)
  {
    int rc = MULIB_UDEV_OK;
    switch (clause->key)
      {
      case MULIB_UDEV_RULES_KEY_ENV:
        switch (clause->op)
          {
          case MULIB_UDEV_RULES_OP_SET:
            rc = mulib_udev_rules_env_put_ (state, clause->argument,
                                            clause->value, 0);
            break;
          case MULIB_UDEV_RULES_OP_SET_FINAL:
            rc = mulib_udev_rules_env_put_ (state, clause->argument,
                                            clause->value, 1);
            break;
          case MULIB_UDEV_RULES_OP_ADD:
            rc = mulib_udev_rules_env_add_ (state, clause->argument,
                                            clause->value);
            break;
          case MULIB_UDEV_RULES_OP_DEL:
            {
              size_t i = mulib_udev_rules_env_find_ (state, clause->argument);
              if (i < state->result.env_count && !state->env_final[i])
                mulib_udev_rules_words_remove_ (state->result.env[i].value,
                                                clause->value);
            }
            break;
          default:
            return MULIB_UDEV_INVALID;
          }
        break;
      case MULIB_UDEV_RULES_KEY_TAG:
        if (clause->op == MULIB_UDEV_RULES_OP_ADD)
          rc = mulib_udev_rules_tag_add_ (state, clause->value);
        else if (clause->op == MULIB_UDEV_RULES_OP_DEL)
          mulib_udev_rules_tag_remove_ (state, clause->value);
        else
          return MULIB_UDEV_INVALID;
        break;
      case MULIB_UDEV_RULES_KEY_SYMLINK:
        if (state->symlink_final)
          break;
        if (clause->op == MULIB_UDEV_RULES_OP_SET
            || clause->op == MULIB_UDEV_RULES_OP_SET_FINAL)
          {
            size_t n = strlen (clause->value);
            if (n >= sizeof (state->result.symlinks[0]))
              return MULIB_UDEV_LIMIT;
            state->result.symlink_count = 0;
            rc = mulib_udev_rules_symlink_add_ (state, clause->value);
            if (rc == MULIB_UDEV_OK
                && clause->op == MULIB_UDEV_RULES_OP_SET_FINAL)
              state->symlink_final = 1;
          }
        else if (clause->op == MULIB_UDEV_RULES_OP_ADD)
          rc = mulib_udev_rules_symlink_add_ (state, clause->value);
        else if (clause->op == MULIB_UDEV_RULES_OP_DEL)
          mulib_udev_rules_symlink_remove_ (state, clause->value);
        else
          return MULIB_UDEV_INVALID;
        break;
      case MULIB_UDEV_RULES_KEY_NAME:
        if (clause->op != MULIB_UDEV_RULES_OP_SET
            && clause->op != MULIB_UDEV_RULES_OP_SET_FINAL)
          return MULIB_UDEV_INVALID;
        if (state->name_final)
          break;
        {
          size_t n = strlen (clause->value);
          if (n >= sizeof (state->result.name))
            return MULIB_UDEV_LIMIT;
          memcpy (state->result.name, clause->value, n + 1);
          state->result.name_set = 1;
          if (clause->op == MULIB_UDEV_RULES_OP_SET_FINAL)
            state->name_final = 1;
        }
        break;
      case MULIB_UDEV_RULES_KEY_RUN:
      case MULIB_UDEV_RULES_KEY_IMPORT:
      case MULIB_UDEV_RULES_KEY_OWNER:
      case MULIB_UDEV_RULES_KEY_GROUP:
      case MULIB_UDEV_RULES_KEY_MODE:
      case MULIB_UDEV_RULES_KEY_WAIT_FOR:
        ++state->result.inert;
        return MULIB_UDEV_OK;
      default:
        return MULIB_UDEV_INVALID;
      }
    if (rc == MULIB_UDEV_OK)
      ++state->result.applied;
    return rc;
  }
  static int
  mulib_udev_rules_glob_ (const char *pattern, const char *value,
                          mulib_udev_rules_op op, int *matched)
  {
    int hit;
    if (!value)
      {
        *matched = 0;
        return MULIB_UDEV_OK;
      }
    hit = mulib_udev_glob_ (pattern, value);
    *matched = op == MULIB_UDEV_RULES_OP_MATCH ? hit : !hit;
    return MULIB_UDEV_OK;
  }
  static int
  mulib_udev_rules_attribute_ (const mulib_udev_rules_context *context,
                               int parent, const char *name, char *value,
                               size_t capacity, size_t *length, int *found)
  {
    int rc;
    *found = 0;
    if (!context->attr)
      return MULIB_UDEV_OK;
    value[0] = 0;
    if (length)
      *length = 0;
    rc = context->attr (context->user, parent, name, value, capacity, length);
    if (rc < 0)
      return MULIB_UDEV_EIO;
    if (!rc)
      return MULIB_UDEV_OK;
    if (!memchr (value, 0, capacity)
        || (length && *length >= capacity))
      return MULIB_UDEV_EIO;
    *found = 1;
    {
      size_t n = length ? *length : strlen (value);
      while (n && mulib_udev_rules_space_ ((unsigned char)value[n - 1]))
        --n;
      value[n] = 0;
      if (length)
        *length = n;
    }
    return MULIB_UDEV_OK;
  }
  static int
  mulib_udev_rules_match_ (const mulib_udev_rules_state_ *state,
                           const mulib_udev_rules_context *context,
                           const mulib_udev_rules_clause *clause,
                           int *matched)
  {
    *matched = 0;
    switch (clause->key)
      {
      case MULIB_UDEV_RULES_KEY_KERNEL:
        return mulib_udev_rules_glob_ (clause->value, context->sysname,
                                       clause->op, matched);
      case MULIB_UDEV_RULES_KEY_SUBSYSTEM:
        return mulib_udev_rules_glob_ (clause->value, context->subsystem,
                                       clause->op, matched);
      case MULIB_UDEV_RULES_KEY_DRIVER:
        return mulib_udev_rules_glob_ (clause->value, context->driver,
                                       clause->op, matched);
      case MULIB_UDEV_RULES_KEY_ACTION:
        return mulib_udev_rules_glob_ (clause->value, context->action,
                                       clause->op, matched);
      case MULIB_UDEV_RULES_KEY_ENV:
        {
          size_t i = mulib_udev_rules_env_find_ (state, clause->argument);
          if (i == state->result.env_count)
            return MULIB_UDEV_OK;
          return mulib_udev_rules_glob_ (clause->value,
                                         state->result.env[i].value,
                                         clause->op, matched);
        }
      case MULIB_UDEV_RULES_KEY_TAG:
        {
          int hit = 0;
          if (!state->result.tag_count)
            return MULIB_UDEV_OK;
          for (size_t i = 0; i < state->result.tag_count; ++i)
            if (mulib_udev_glob_ (clause->value, state->result.tags[i]))
              {
                hit = 1;
                break;
              }
          *matched = clause->op == MULIB_UDEV_RULES_OP_MATCH ? hit : !hit;
          return MULIB_UDEV_OK;
        }
      case MULIB_UDEV_RULES_KEY_ATTR:
      case MULIB_UDEV_RULES_KEY_ATTRS:
      case MULIB_UDEV_RULES_KEY_TEST:
        {
          char value[MULIB_UDEV_RULES_VALUE_CAP];
          size_t length = 0;
          int found, rc;
          rc = mulib_udev_rules_attribute_ (
              context, clause->key == MULIB_UDEV_RULES_KEY_ATTRS,
              clause->argument, value, sizeof (value), &length, &found);
          if (rc != MULIB_UDEV_OK)
            return rc;
          if (clause->key == MULIB_UDEV_RULES_KEY_TEST && !clause->value[0])
            {
              *matched
                  = clause->op == MULIB_UDEV_RULES_OP_MATCH ? found : !found;
              return MULIB_UDEV_OK;
            }
          if (!found)
            return MULIB_UDEV_OK;
          return mulib_udev_rules_glob_ (clause->value, value, clause->op,
                                         matched);
        }
      default:
        return MULIB_UDEV_INVALID;
      }
  }
  static int
  mulib_udev_rules_clause_valid_ (const mulib_udev_rules_clause *clause)
  {
    if (clause->key <= MULIB_UDEV_RULES_KEY_NONE
        || clause->key > MULIB_UDEV_RULES_KEY_WAIT_FOR
        || clause->op < MULIB_UDEV_RULES_OP_MATCH
        || clause->op > MULIB_UDEV_RULES_OP_SET_FINAL
        || !mulib_udev_rules_op_valid_ (clause->key, clause->op)
        || !memchr (clause->value, 0, sizeof (clause->value))
        || !memchr (clause->argument, 0, sizeof (clause->argument)))
      return 0;
    switch (mulib_udev_rules_argument_mode_ (clause->key))
      {
      case 1:
        return clause->argument[0] != 0;
      case 2:
        return 1;
      default:
        return clause->argument[0] == 0;
      }
  }
  int
  mulib_udev_rules_eval (const mulib_udev_rules *rules,
                         const mulib_udev_rules_context *context,
                         mulib_udev_rules_result *out)
  {
    mulib_udev_rules_state_ state;
    if (!rules || !context || !out
        || rules->count > MULIB_UDEV_RULES_LINES_MAX
        || context->env_count > MULIB_UDEV_RULES_ENV_MAX
        || (context->env_count && !context->env))
      return MULIB_UDEV_INVALID;
    for (size_t i = 0; i < rules->count; ++i)
      {
        const mulib_udev_rules_line *line = &rules->lines[i];
        if (!line->count || line->count > MULIB_UDEV_RULES_CLAUSES_MAX)
          return MULIB_UDEV_INVALID;
        for (size_t j = 0; j < line->count; ++j)
          if (!mulib_udev_rules_clause_valid_ (&line->clauses[j]))
            return MULIB_UDEV_INVALID;
      }
    memset (&state, 0, sizeof (state));
    for (size_t i = 0; i < context->env_count; ++i)
      {
        const mulib_udev_rules_variable *variable = &context->env[i];
        int rc;
        if (!variable->key || !variable->value
            || !mulib_udev_db_key_ (variable->key, strlen (variable->key))
            || strlen (variable->value)
                   >= sizeof (state.result.env[0].value)
            || mulib_udev_rules_env_find_ (&state, variable->key)
                   != state.result.env_count)
          return MULIB_UDEV_INVALID;
        rc = mulib_udev_rules_env_put_ (&state, variable->key,
                                        variable->value, 0);
        if (rc != MULIB_UDEV_OK)
          return rc;
      }
    for (size_t i = 0; i < rules->count; ++i)
      {
        const mulib_udev_rules_line *line = &rules->lines[i];
        int matched = 1;
        for (size_t j = 0; j < line->count; ++j)
          {
            const mulib_udev_rules_clause *clause = &line->clauses[j];
            int hit, rc;
            if (clause->op != MULIB_UDEV_RULES_OP_MATCH
                && clause->op != MULIB_UDEV_RULES_OP_NOMATCH)
              continue;
            rc = mulib_udev_rules_match_ (&state, context, clause, &hit);
            if (rc != MULIB_UDEV_OK)
              return rc;
            if (!hit)
              {
                matched = 0;
                break;
              }
          }
        if (!matched)
          continue;
        ++state.result.matched_lines;
        for (size_t j = 0; j < line->count; ++j)
          {
            const mulib_udev_rules_clause *clause = &line->clauses[j];
            int rc;
            if (clause->op == MULIB_UDEV_RULES_OP_MATCH
                || clause->op == MULIB_UDEV_RULES_OP_NOMATCH)
              continue;
            rc = mulib_udev_rules_apply_ (&state, clause);
            if (rc != MULIB_UDEV_OK)
              return rc;
          }
      }
    *out = state.result;
    return MULIB_UDEV_OK;
  }
  int
  mulib_udev_rules_store (const mulib_udev_rules_result *result,
                          mulib_udev_db_record *record)
  {
    mulib_udev_db_record copy;
    char joined[MULIB_UDEV_RULES_VALUE_CAP];
    if (!result || !record || record->count > 32
        || result->env_count > MULIB_UDEV_RULES_ENV_MAX
        || result->tag_count > MULIB_UDEV_RULES_TAG_MAX
        || result->symlink_count > MULIB_UDEV_RULES_SYMLINK_MAX)
      return MULIB_UDEV_INVALID;
    copy = *record;
    for (size_t i = 0; i < result->env_count; ++i)
      {
        const mulib_udev_db_property *property = &result->env[i];
        int rc;
        if (!property->key[0] || !memchr (property->key, 0,
                                          sizeof (property->key))
            || !memchr (property->value, 0, sizeof (property->value)))
          return MULIB_UDEV_INVALID;
        rc = mulib_udev_db_set_ (&copy, property->key,
                                 strlen (property->key), property->value);
        if (rc != MULIB_UDEV_OK)
          return rc;
      }
    if (result->tag_count)
      {
        size_t used = 0;
        for (size_t i = 0; i < result->tag_count; ++i)
          {
            size_t n;
            if (!memchr (result->tags[i], 0, sizeof (result->tags[i])))
              return MULIB_UDEV_INVALID;
            n = strlen (result->tags[i]);
            if (!n)
              return MULIB_UDEV_INVALID;
            if (used)
              {
                if (used + 1 + n >= sizeof (joined))
                  return MULIB_UDEV_LIMIT;
                joined[used++] = ' ';
              }
            else if (n >= sizeof (joined))
              return MULIB_UDEV_LIMIT;
            memcpy (joined + used, result->tags[i], n);
            used += n;
          }
        joined[used] = 0;
        {
          int rc = mulib_udev_db_set_ (&copy, "TAG", 3, joined);
          if (rc != MULIB_UDEV_OK)
            return rc;
        }
      }
    if (result->symlink_count)
      {
        size_t used = 0;
        for (size_t i = 0; i < result->symlink_count; ++i)
          {
            size_t n;
            if (!memchr (result->symlinks[i], 0,
                         sizeof (result->symlinks[i])))
              return MULIB_UDEV_INVALID;
            n = strlen (result->symlinks[i]);
            if (!n)
              return MULIB_UDEV_INVALID;
            if (used)
              {
                if (used + 1 + n >= sizeof (joined))
                  return MULIB_UDEV_LIMIT;
                joined[used++] = ' ';
              }
            else if (n >= sizeof (joined))
              return MULIB_UDEV_LIMIT;
            memcpy (joined + used, result->symlinks[i], n);
            used += n;
          }
        joined[used] = 0;
        {
          int rc = mulib_udev_db_set_ (&copy, "SYMLINK", 7, joined);
          if (rc != MULIB_UDEV_OK)
            return rc;
        }
      }
    if (result->name_set)
      {
        if (!memchr (result->name, 0, sizeof (result->name)))
          return MULIB_UDEV_INVALID;
        {
          int rc = mulib_udev_db_set_ (&copy, "NAME", 4, result->name);
          if (rc != MULIB_UDEV_OK)
            return rc;
        }
      }
    *record = copy;
    return MULIB_UDEV_OK;
  }
  int
  mulib_udev_properties_parse (const char *bytes, size_t length,
                               mulib_udev_properties *out)
  {
    mulib_udev_properties result;
    size_t pos = 0;
    if (!out || (!bytes && length))
      return MULIB_UDEV_INVALID;
    if (length > 65536)
      return MULIB_UDEV_LIMIT;
    memset (&result, 0, sizeof (result));
    while (pos < length)
      {
        size_t start = pos, eq, end;
        while (pos < length && bytes[pos] != '\n')
          ++pos;
        end = pos;
        if (pos < length)
          ++pos;
        eq = start;
        while (eq < end && mulib_udev_key_byte_ ((unsigned char)bytes[eq]))
          ++eq;
        if (eq == start || eq == end || bytes[eq] != '=')
          return MULIB_UDEV_INVALID;
        if (memchr (bytes + eq + 1, '\0', end - eq - 1))
          return MULIB_UDEV_INVALID;
        if (result.count == 64)
          return MULIB_UDEV_LIMIT;
        for (size_t i = 0; i < result.count; ++i)
          if (result.entries[i].key.length == eq - start
              && !memcmp (result.entries[i].key.data, bytes + start, eq - start))
            return MULIB_UDEV_INVALID;
        result.entries[result.count].key.data = bytes + start;
        result.entries[result.count].key.length = eq - start;
        result.entries[result.count].value.data = bytes + eq + 1;
        result.entries[result.count].value.length = end - eq - 1;
        ++result.count;
      }
    *out = result;
    return MULIB_UDEV_OK;
  }
  int
  mulib_udev_properties_get (const mulib_udev_properties *properties,
                             const char *key, mulib_udev_span *value)
  {
    size_t length;
    if (!properties || !key || !value || properties->count > 64)
      return 0;
    length = strlen (key);
    for (size_t i = 0; i < properties->count; ++i)
      if (properties->entries[i].key.data
          && properties->entries[i].key.length == length
          && !memcmp (properties->entries[i].key.data, key, length))
        {
          *value = properties->entries[i].value;
          return 1;
        }
    return 0;
  }
  int
  mulib_udev_runtime_records_parse (const char *bytes, size_t length,
                                    mulib_udev_runtime_records *out)
  {
    mulib_udev_runtime_records result;
    size_t pos = 0;
    if (!out || (!bytes && length))
      return MULIB_UDEV_INVALID;
    if (length > 65536)
      return MULIB_UDEV_LIMIT;
    memset (&result, 0, sizeof (result));
    while (pos < length)
      {
        size_t start = pos, end;
        while (pos < length && bytes[pos] != '\n')
          ++pos;
        end = pos;
        if (pos < length)
          ++pos;
        if (end - start < 2 || bytes[start + 1] != ':'
            || memchr (bytes + start, '\0', end - start))
          return MULIB_UDEV_INVALID;
        if (result.count == 128)
          return MULIB_UDEV_LIMIT;
        result.entries[result.count].tag = bytes[start];
        result.entries[result.count].value.data = bytes + start + 2;
        result.entries[result.count].value.length = end - start - 2;
        ++result.count;
      }
    *out = result;
    return MULIB_UDEV_OK;
  }
  int
  mulib_udev_runtime_parse (const char *bytes, size_t length,
                            mulib_udev_properties *out)
  {
    mulib_udev_properties result;
    size_t pos = 0;
    if (!out || (!bytes && length))
      return MULIB_UDEV_INVALID;
    if (length > 65536)
      return MULIB_UDEV_LIMIT;
    memset (&result, 0, sizeof (result));
    while (pos < length)
      {
        size_t start = pos, end, eq;
        while (pos < length && bytes[pos] != '\n')
          ++pos;
        end = pos;
        if (pos < length)
          ++pos;
        if (end - start < 2 || bytes[start + 1] != ':'
            || memchr (bytes + start, '\0', end - start))
          return MULIB_UDEV_INVALID;
        if (bytes[start] != 'E')
          continue;
        eq = start + 2;
        while (eq < end && mulib_udev_key_byte_ ((unsigned char)bytes[eq]))
          ++eq;
        if (eq == start + 2 || eq == end || bytes[eq] != '=')
          return MULIB_UDEV_INVALID;
        if (result.count == 64)
          return MULIB_UDEV_LIMIT;
        for (size_t i = 0; i < result.count; ++i)
          if (result.entries[i].key.length == eq - start - 2
              && !memcmp (result.entries[i].key.data, bytes + start + 2,
                          eq - start - 2))
            return MULIB_UDEV_INVALID;
        result.entries[result.count].key.data = bytes + start + 2;
        result.entries[result.count].key.length = eq - start - 2;
        result.entries[result.count].value.data = bytes + eq + 1;
        result.entries[result.count].value.length = end - eq - 1;
        ++result.count;
      }
    *out = result;
    return MULIB_UDEV_OK;
  }
  static int
  mulib_udev_runtime_id_valid_ (const char *id)
  {
    const char *p;
    if (!id || !*id || strchr (id, '/') || mulib_sysfs_validate (id))
      return 0;
    p = id + 1;
    if (*id == '+')
      {
        const char *colon = strchr (p, ':');
        return colon && colon != p && colon[1];
      }
    if (*id != 'c' && *id != 'b' && *id != 'n')
      return 0;
    if (*p < '0' || *p > '9')
      return 0;
    while (*p >= '0' && *p <= '9')
      ++p;
    if (*id == 'n')
      return !*p;
    if (*p++ != ':' || *p < '0' || *p > '9')
      return 0;
    while (*p >= '0' && *p <= '9')
      ++p;
    return !*p;
  }
  mulib_vfs_result
  mulib_udev_runtime_read_records_id (const mulib_sysfs *runtime,
                                      const char *id, char *buffer,
                                      size_t capacity, size_t *length,
                                      mulib_udev_runtime_records *out)
  {
    mulib_vfs_result rc;
    int parsed;
    if (length)
      *length = 0;
    if (!runtime || !buffer || !capacity || !length || !out
        || !mulib_udev_runtime_id_valid_ (id))
      {
        if (buffer && capacity)
          buffer[0] = 0;
        return MULIB_VFS_EINVAL;
      }
    rc = mulib_sysfs_read (runtime, id, buffer, capacity, length);
    if (rc)
      return rc;
    parsed = mulib_udev_runtime_records_parse (buffer, *length, out);
    if (parsed == MULIB_UDEV_OK)
      return MULIB_VFS_OK;
    *length = 0;
    buffer[0] = 0;
    return parsed == MULIB_UDEV_LIMIT ? MULIB_VFS_ELIMIT : MULIB_VFS_EFORMAT;
  }
  mulib_vfs_result
  mulib_udev_runtime_read_id (const mulib_sysfs *runtime, const char *id,
                              char *buffer, size_t capacity, size_t *length,
                              mulib_udev_properties *out)
  {
    mulib_vfs_result rc;
    int parsed;
    if (length)
      *length = 0;
    if (!runtime || !buffer || !capacity || !length || !out
        || !mulib_udev_runtime_id_valid_ (id))
      {
        if (buffer && capacity)
          buffer[0] = 0;
        return MULIB_VFS_EINVAL;
      }
    rc = mulib_sysfs_read (runtime, id, buffer, capacity, length);
    if (rc)
      return rc;
    parsed = mulib_udev_runtime_parse (buffer, *length, out);
    if (parsed == MULIB_UDEV_OK)
      return MULIB_VFS_OK;
    *length = 0;
    buffer[0] = 0;
    return parsed == MULIB_UDEV_LIMIT ? MULIB_VFS_ELIMIT : MULIB_VFS_EFORMAT;
  }
  mulib_vfs_result
  mulib_udev_runtime_read (const mulib_sysfs *runtime,
                           const mulib_devfs_device *device, char *buffer,
                           size_t capacity, size_t *length,
                           mulib_udev_properties *out)
  {
    char name[sizeof ("c4294967295:4294967295")];
    int n;
    if (length)
      *length = 0;
    if (!runtime || !device || !buffer || !capacity || !length || !out
        || (device->kind != MULIB_DEVFS_CHAR
            && device->kind != MULIB_DEVFS_BLOCK))
      {
        if (buffer && capacity)
          buffer[0] = 0;
        return MULIB_VFS_EINVAL;
      }
    n = snprintf (name, sizeof (name), "%c%" PRIu32 ":%" PRIu32,
                  device->kind == MULIB_DEVFS_CHAR ? 'c' : 'b',
                  device->major_id, device->minor_id);
    if (n < 0 || (size_t)n >= sizeof (name))
      {
        buffer[0] = 0;
        return MULIB_VFS_EIO;
      }
    return mulib_udev_runtime_read_id (runtime, name, buffer, capacity, length,
                                      out);
  }
  mulib_vfs_result
  mulib_udev_read_properties (const mulib_sysfs *sys, const char *device,
                               char *buffer, size_t capacity, size_t *length,
                               mulib_udev_properties *out)
  {
    char relative[MULIB_VFS_PATH_CAP];
    size_t n;
    mulib_vfs_result rc;
    int parsed;
    if (length)
      *length = 0;
    if (!sys || !buffer || !capacity || !length || !out)
      return MULIB_VFS_EINVAL;
    rc = mulib_sysfs_validate (device);
    if (rc)
      {
        buffer[0] = 0;
        return rc;
      }
    n = strlen (device);
    if (n + sizeof ("/uevent") > sizeof (relative))
      {
        buffer[0] = 0;
        return MULIB_VFS_ELIMIT;
      }
    memcpy (relative, device, n);
    memcpy (relative + n, "/uevent", sizeof ("/uevent"));
    rc = mulib_sysfs_read (sys, relative, buffer, capacity, length);
    if (rc)
      return rc;
    parsed = mulib_udev_properties_parse (buffer, *length, out);
    if (parsed == MULIB_UDEV_OK)
      return MULIB_VFS_OK;
    *length = 0;
    buffer[0] = 0;
    return parsed == MULIB_UDEV_LIMIT ? MULIB_VFS_ELIMIT : MULIB_VFS_EFORMAT;
  }
  int
  mulib_udev_match (const mulib_udev_event_t *event,
                    const mulib_udev_filter *filter)
  {
    const char *v, *name;
    if (!event || !filter || !event->action || !event->path
        || event->path[0] != '/' || event->count > 64
        || (!!filter->property_key != !!filter->property_value))
      return MULIB_UDEV_INVALID;
    if (filter->action
        && (strlen (filter->action) != event->action_length
            || memcmp (filter->action, event->action, event->action_length)))
      return 0;
    name = strrchr (event->path, '/');
    if (filter->sysname && strcmp (filter->sysname, name + 1))
      return 0;
    if (filter->subsystem)
      {
        v = mulib_udev_get (event, "SUBSYSTEM");
        if (!v || strcmp (v, filter->subsystem))
          return 0;
      }
    if (filter->devtype)
      {
        v = mulib_udev_get (event, "DEVTYPE");
        if (!v || strcmp (v, filter->devtype))
          return 0;
      }
    if (filter->property_key)
      {
        v = mulib_udev_get (event, filter->property_key);
        if (!v || strcmp (v, filter->property_value))
          return 0;
      }
    return 1;
  }
  mulib_vfs_result
  mulib_udev_seqnum (const mulib_udev_event_t *event, uint64_t *value)
  {
    const char *p;
    uint64_t result = 0;
    if (!event || !value || event->count > 64)
      return MULIB_VFS_EINVAL;
    p = mulib_udev_get (event, "SEQNUM");
    if (!p)
      return MULIB_VFS_ENOENT;
    if (!*p)
      return MULIB_VFS_EFORMAT;
    for (; *p; ++p)
      {
        unsigned digit = (unsigned char)*p - (unsigned)'0';
        if (digit > 9)
          return MULIB_VFS_EFORMAT;
        if (result > (UINT64_MAX - digit) / 10)
          return MULIB_VFS_ELIMIT;
        result = result * 10 + digit;
      }
    *value = result;
    return MULIB_VFS_OK;
  }
  typedef struct mulib_udev_enumeration_
  {
    char relative[MULIB_VFS_PATH_CAP];
    size_t prefix;
    mulib_udev_visit visit;
    void *user;
    mulib_vfs_result error;
  } mulib_udev_enumeration_;
  static int
  mulib_udev_enumerate_visit_ (void *user, const char *name,
                               const mulib_vfs_stat *info)
  {
    mulib_udev_enumeration_ *state = (mulib_udev_enumeration_ *)user;
    size_t length;
    if (!name || !info)
      {
        state->error = MULIB_VFS_EFORMAT;
        return 1;
      }
    if (info->kind != MULIB_VFS_DIRECTORY)
      return 0;
    state->error = mulib_sysfs_validate (name);
    if (state->error || strchr (name, '/'))
      {
        state->error = MULIB_VFS_EFORMAT;
        return 1;
      }
    length = strlen (name);
    if (length >= sizeof (state->relative) - state->prefix)
      {
        state->error = MULIB_VFS_ELIMIT;
        return 1;
      }
    memcpy (state->relative + state->prefix, name, length + 1);
    return state->visit (state->user, name, state->relative);
  }
  mulib_vfs_result
  mulib_udev_enumerate_class (const mulib_sysfs *sys, const char *subsystem,
                              mulib_udev_visit visit, void *user)
  {
    mulib_udev_enumeration_ state;
    mulib_vfs_result rc;
    size_t n;
    if (!sys || !subsystem || !visit)
      return MULIB_VFS_EINVAL;
    rc = mulib_sysfs_validate (subsystem);
    if (rc)
      return rc;
    if (strchr (subsystem, '/'))
      return MULIB_VFS_EINVAL;
    n = strlen (subsystem);
    if (n + sizeof ("class//") > sizeof (state.relative))
      return MULIB_VFS_ELIMIT;
    memcpy (state.relative, "class/", 6);
    memcpy (state.relative + 6, subsystem, n + 1);
    state.prefix = n + 7;
    state.visit = visit;
    state.user = user;
    state.error = MULIB_VFS_OK;
    /* The callback appends names after the separator. */
    state.relative[n + 6] = 0;
    {
      char directory[MULIB_VFS_PATH_CAP];
      memcpy (directory, state.relative, n + 7);
      state.relative[n + 6] = '/';
      rc = mulib_sysfs_list (sys, directory, mulib_udev_enumerate_visit_,
                             &state);
    }
    return state.error ? state.error : rc;
  }
  int
  mulib_udev_parse (const void *bytes, size_t n, mulib_udev_event_t *out)
  {
    const char *s = (const char *)bytes, *end, *at;
    size_t pos;
    mulib_udev_event_t e;
    mulib_parsec_parser_t lower = mulib_parsec_range ('a', 'z'),
                          printable = mulib_parsec_range (33, 255);
    mulib_parsec_parser_t header[5], grammar, keys[3], key, field[4],
        field_grammar;
    if (!s || !out || !n || n > 65536)
      return n > 65536 ? MULIB_UDEV_LIMIT : MULIB_UDEV_INVALID;
    end = (const char *)memchr (s, 0, n);
    if (!end)
      return MULIB_UDEV_INVALID;
    at = (const char *)memchr (s, '@', (size_t)(end - s));
    if (!at)
      return MULIB_UDEV_INVALID;
    header[0] = mulib_parsec_repeat (&lower, 1, 32);
    header[1] = mulib_parsec_byte ('@');
    header[2] = mulib_parsec_byte ('/');
    header[3] = mulib_parsec_repeat (&printable, 0, 65536);
    header[4] = mulib_parsec_end ();
    grammar = mulib_parsec_sequence (header, 5);
    if (!mulib_udev_match_ (&grammar, s, (size_t)(end - s)))
      return MULIB_UDEV_INVALID;
    memset (&e, 0, sizeof (e));
    e.action = s;
    e.action_length = (size_t)(at - s);
    e.path = at + 1;
    keys[0] = mulib_parsec_range ('A', 'Z');
    keys[1] = mulib_parsec_range ('0', '9');
    keys[2] = mulib_parsec_byte ('_');
    key = mulib_parsec_choice (keys, 3);
    field[0] = mulib_parsec_repeat (&key, 1, 65536);
    field[1] = mulib_parsec_byte ('=');
    printable = mulib_parsec_range (1, 255);
    field[2] = mulib_parsec_repeat (&printable, 0, 65536);
    field[3] = mulib_parsec_end ();
    field_grammar = mulib_parsec_sequence (field, 4);
    pos = (size_t)(end - s) + 1;
    while (pos < n)
      {
        const char *equals;
        if (!s[pos])
          {
            for (; pos < n; ++pos)
              if (s[pos])
                return MULIB_UDEV_INVALID;
            break;
          }
        end = (const char *)memchr (s + pos, 0, n - pos);
        if (!end)
          return MULIB_UDEV_INVALID;
        if (e.count == 64)
          return MULIB_UDEV_LIMIT;
        if (!mulib_udev_match_ (&field_grammar, s + pos,
                                (size_t)(end - s) - pos))
          return MULIB_UDEV_INVALID;
        equals = (const char *)memchr (s + pos, '=', (size_t)(end - s) - pos);
        for (size_t i = 0; i < e.count; ++i)
          if (e.properties[i].key_length == (size_t)(equals - (s + pos))
              && !memcmp (e.properties[i].key, s + pos,
                          e.properties[i].key_length))
            return MULIB_UDEV_INVALID;
        e.properties[e.count].key = s + pos;
        e.properties[e.count].key_length = (size_t)(equals - (s + pos));
        e.properties[e.count++].value = equals + 1;
        pos = (size_t)(end - s) + 1;
      }
    {
      const char *action = mulib_udev_get (&e, "ACTION"),
                 *path = mulib_udev_get (&e, "DEVPATH");
      if ((action
           && (strlen (action) != e.action_length
               || memcmp (action, e.action, e.action_length)))
          || (path && strcmp (path, e.path)))
        return MULIB_UDEV_INVALID;
    }
    *out = e;
    return MULIB_UDEV_OK;
  }
  mulib_vfs_result
  mulib_udev_sysfs_path (const mulib_udev_event_t *event, const mulib_sysfs *sys,
                        char *output, size_t capacity)
  {
    if (!event || !event->path || event->path[0] != '/')
      return MULIB_VFS_EINVAL;
    return mulib_sysfs_resolve (sys, event->path + 1, output, capacity);
  }
  static mulib_vfs_result
  mulib_udev_attribute_path_ (const mulib_udev_event_t *event,
                             const char *attribute, char *path, size_t capacity)
  {
    const char *device;
    size_t base_length, attr_length;
    mulib_vfs_result rc;
    if (!event || !event->path || event->path[0] != '/')
      return MULIB_VFS_EINVAL;
    device = event->path + 1;
    rc = mulib_sysfs_validate (device);
    if (!rc)
      rc = mulib_sysfs_validate (attribute);
    if (rc)
      return rc;
    base_length = strlen (device);
    attr_length = strlen (attribute);
    if (base_length + 1 + attr_length >= capacity)
      return MULIB_VFS_ELIMIT;
    memcpy (path, device, base_length);
    path[base_length] = '/';
    memcpy (path + base_length + 1, attribute, attr_length + 1);
    return MULIB_VFS_OK;
  }
  mulib_vfs_result
  mulib_udev_read_attr (const mulib_udev_event_t *event, const mulib_sysfs *sys,
                        const char *attribute, char *output, size_t capacity,
                        size_t *length)
  {
    char path[MULIB_VFS_PATH_CAP];
    mulib_vfs_result rc = mulib_udev_attribute_path_ (event, attribute, path,
                                                     sizeof (path));
    if (rc)
      {
        if (length)
          *length = 0;
        if (output && capacity)
          output[0] = 0;
        return rc;
      }
    return mulib_sysfs_read (sys, path, output, capacity, length);
  }
  mulib_vfs_result
  mulib_udev_devnode_path (const mulib_udev_event_t *event, const mulib_devfs *dev,
                           char *output, size_t capacity)
  {
    const char *name = mulib_udev_get (event, "DEVNAME");
    if (!event || !dev || !output || !capacity)
      return MULIB_VFS_EINVAL;
    if (!name)
      return MULIB_VFS_ENOENT;
    return mulib_devfs_resolve (dev, name, output, capacity);
  }
  static int
  mulib_udev_number_matches_ (const char *text, uint32_t expected)
  {
    uint32_t n = 0;
    if (!text || !*text)
      return 0;
    for (; *text; ++text)
      {
        unsigned digit = (unsigned char)*text - (unsigned)'0';
        if (digit > 9 || n > (UINT32_MAX - digit) / 10)
          return 0;
        n = n * 10 + digit;
      }
    return n == expected;
  }
  mulib_vfs_result
  mulib_udev_device_info (const mulib_udev_event_t *event, const mulib_sysfs *sys,
                         const mulib_devfs *dev, mulib_devfs_device *out)
  {
    char path[MULIB_VFS_PATH_CAP];
    const char *name, *major_text, *minor_text, *subsystem;
    uint32_t major_id, minor_id;
    mulib_devfs_device found;
    mulib_vfs_result rc;
    if (!event || !sys || !dev || !out)
      return MULIB_VFS_EINVAL;
    name = mulib_udev_get (event, "DEVNAME");
    if (!name)
      return MULIB_VFS_ENOENT;
    rc = mulib_udev_attribute_path_ (event, "dev", path, sizeof (path));
    if (!rc)
      rc = mulib_devfs_stat (dev, name, &found);
    if (!rc)
      rc = mulib_sysfs_read_devnum (sys, path, &major_id, &minor_id);
    if (rc)
      return rc;
    major_text = mulib_udev_get (event, "MAJOR");
    minor_text = mulib_udev_get (event, "MINOR");
    subsystem = mulib_udev_get (event, "SUBSYSTEM");
    if (found.major_id != major_id || found.minor_id != minor_id
        || ((major_text || minor_text)
            && (!mulib_udev_number_matches_ (major_text, major_id)
                || !mulib_udev_number_matches_ (minor_text, minor_id)))
        || (subsystem
            && found.kind != (!strcmp (subsystem, "block") ? MULIB_DEVFS_BLOCK
                                                            : MULIB_DEVFS_CHAR)))
      return MULIB_VFS_EFORMAT;
    *out = found;
    return MULIB_VFS_OK;
  }
  mulib_vfs_result
  mulib_udev_open_device (const mulib_udev_event_t *event, const mulib_sysfs *sys,
                         const mulib_devfs *dev, int *fd)
  {
    mulib_devfs_device identity;
    mulib_vfs_result rc;
    if (!fd)
      return MULIB_VFS_EINVAL;
    rc = mulib_udev_device_info (event, sys, dev, &identity);
    if (rc)
      return rc;
    return mulib_devfs_open_device (dev, mulib_udev_get (event, "DEVNAME"),
                                    &identity, fd);
  }
  int
  mulib_udev_monitor_open (mulib_udev_monitor_t *m)
  {
    if (!m)
      return MULIB_UDEV_INVALID;
    if (m->fd != -1)
      return MULIB_UDEV_ESTATE;
#ifdef __linux__
    {
      struct sockaddr_nl address;
      int fd, error;
      fd = socket (AF_NETLINK, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK,
                   NETLINK_KOBJECT_UEVENT);
      if (fd < 0)
        return MULIB_UDEV_EIO;
      memset (&address, 0, sizeof (address));
      address.nl_family = AF_NETLINK;
      address.nl_groups = 1;
      if (bind (fd, (struct sockaddr *)&address, sizeof (address)) < 0)
        {
          error = errno;
          (void)close (fd);
          errno = error;
          return MULIB_UDEV_EIO;
        }
      m->fd = fd;
      return MULIB_UDEV_OK;
    }
#else
  return MULIB_UDEV_ENOTSUP;
#endif
  }
  int
  mulib_udev_monitor_close (mulib_udev_monitor_t *m)
  {
    if (!m)
      return MULIB_UDEV_INVALID;
    if (m->fd == -1)
      return MULIB_UDEV_OK;
#ifdef __linux__
    {
      int fd = m->fd;
      m->fd = -1;
      return close (fd) < 0 ? MULIB_UDEV_EIO : MULIB_UDEV_OK;
    }
#else
  return MULIB_UDEV_ENOTSUP;
#endif
  }
  int
  mulib_udev_monitor_set_receive_buffer (const mulib_udev_monitor_t *m,
                                         int bytes)
  {
    if (!m || m->fd < 0 || bytes <= 0)
      return MULIB_UDEV_INVALID;
#ifdef __linux__
    return setsockopt (m->fd, SOL_SOCKET, SO_RCVBUF, &bytes, sizeof (bytes)) < 0
               ? MULIB_UDEV_EIO : MULIB_UDEV_OK;
#else
    return MULIB_UDEV_ENOTSUP;
#endif
  }
  int
  mulib_udev_monitor_read (const mulib_udev_monitor_t *m, void *buffer,
                           size_t cap, size_t *length, mulib_udev_event_t *out)
  {
    if (length)
      *length = 0;
    if (!m || m->fd < 0 || !buffer || !cap || !out)
      return MULIB_UDEV_INVALID;
#ifdef __linux__
    {
      struct sockaddr_nl sender;
      struct iovec iov;
      struct msghdr msg;
      ssize_t n;
      int rc;
      memset (&sender, 0, sizeof (sender));
      memset (&msg, 0, sizeof (msg));
      iov.iov_base = buffer;
      iov.iov_len = cap;
      msg.msg_name = &sender;
      msg.msg_namelen = sizeof (sender);
      msg.msg_iov = &iov;
      msg.msg_iovlen = 1;
      do
        {
          n = recvmsg (m->fd, &msg, 0);
        }
      while (n < 0 && errno == EINTR);
      if (n < 0)
        {
          if (errno == EAGAIN || errno == EWOULDBLOCK)
            return MULIB_UDEV_AGAIN;
          if (errno == ENOBUFS)
            return MULIB_UDEV_LOST;
          return MULIB_UDEV_EIO;
        }
      if (msg.msg_flags & MSG_TRUNC)
        return MULIB_UDEV_LIMIT;
      if (msg.msg_namelen != sizeof (sender) || sender.nl_family != AF_NETLINK
          || sender.nl_pid != 0)
        return MULIB_UDEV_INVALID;
      rc = mulib_udev_parse (buffer, (size_t)n, out);
      if (rc == MULIB_UDEV_OK && length)
        *length = (size_t)n;
      return rc;
    }
#else
  return MULIB_UDEV_ENOTSUP;
#endif
  }
#ifdef __cplusplus
}
#endif
#endif
