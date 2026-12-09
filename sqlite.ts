import { native } from "ziran/host";

export type SqlValue = string | number | null;

export type SqlRow = Record<string, SqlValue>;

export interface Database {
  ready: () => boolean;
  error: () => string;
  exec: (sql: string) => void;
  run: (sql: string, parameters: SqlValue[]) => number;
  query: (sql: string, parameters: SqlValue[]) => SqlRow[];
  close: () => void;
}

export const open: (name: string) => Database = native("sqlite.open");
