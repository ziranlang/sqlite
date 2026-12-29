#ifndef ZIRAN_SQLITE_OPS_H
#define ZIRAN_SQLITE_OPS_H

/* sqlite.statement(op, capability, index, payload). Only the provider sees
 * SQLite pointers. Variable-width data travels as owned byte strings and Uint8Arrays.
 */
enum {
  ZSQL_OPEN,
  ZSQL_SLEEP,
  ZSQL_ERRSTR,
  ZSQL_CLOSE,
  ZSQL_ERROR,
  ZSQL_MESSAGE,
  ZSQL_TIMEOUT,
  ZSQL_LIMIT,
  ZSQL_PREPARE,
  ZSQL_FINALIZE,
  ZSQL_RESET,
  ZSQL_STEP,
  ZSQL_CLEAR,
  ZSQL_INDEX,
  ZSQL_NULL,
  ZSQL_TEXT,
  ZSQL_BLOB,
  ZSQL_INT64,
  ZSQL_DOUBLE,
  ZSQL_COUNT,
  ZSQL_NAME,
  ZSQL_TYPE,
  ZSQL_BYTES,
  ZSQL_GET_TEXT,
  ZSQL_GET_BLOB,
  ZSQL_GET_INT64,
  ZSQL_GET_DOUBLE,
  ZSQL_GET_INT
};
#endif
