import { openAt, int64, type SqlInt64 } from "../sqlite";

export function roundTrip(root: string): void {
  const db = openAt(root, "typed.db", { create: true, busyTimeoutMs: 25 });
  db.exec("CREATE TABLE IF NOT EXISTS values_table(b BLOB, n INTEGER)");
  db.run("INSERT INTO values_table VALUES (?,?)", [
    new Uint8Array([0, 255, 0]).subarray(1),
    int64("9223372036854775807")
  ]);
  const row = db.query("SELECT b,n FROM values_table", [])[0];
  const bytes = row.b as Uint8Array;
  const exact = row.n as SqlInt64;
  if (bytes[0] !== 255 || exact.int64 !== "9223372036854775807" || !db.autocommit()) {
    throw new Error("SQLite exact values mismatch");
  }
  db.close();
}
