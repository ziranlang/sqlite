import { native } from "ziran";

export interface SqlInt64 {
  readonly int64: string;
}

export const int64: (decimal: string) => SqlInt64 = native("sqlite.int64");
export type SqlValue = string | number | boolean | null | Uint8Array | SqlInt64;

export interface OpenOptions {
  readOnly?: boolean;
  create?: boolean;
  busyTimeoutMs?: number;
  /** Let SQL load native extensions. The app must allow them in ziran.toml. */
  nativeExtensions?: boolean;
}

export type SqlRow = Record<string, SqlValue>;

export interface Database {
  ready: () => boolean;
  error: () => string;
  exec: (sql: string) => void;
  run: (sql: string, parameters: SqlValue[]) => number;
  query: (sql: string, parameters: SqlValue[]) => SqlRow[];
  close: () => void;
  autocommit: () => boolean;
}

export const open: (name: string) => Database = native("sqlite.open");
/** Live database in a private stable directory; defaults to existing-only RW. */
export const openAt: (root: string, name: string, options?: OpenOptions) => Database =
  native("sqlite.openAt");

/** Opens an imported database snapshot without modifying its bytes. */
export const openReadOnly: (root: string, name: string) => Database =
  native("sqlite.openReadOnly");
