import { env } from "ziran/process/command";
import { openAt } from "ziran/sqlite/sqlite";

const folder = env("SQLITE_TEST_EXTENSIONS") ?? "";
const files = env("SQLITE_TEST_DIR") ?? "";
const quoted = "'" + folder + "/library.so'";

function failure(action: () => void): string {
  try {
    action();
  } catch (error) {
    return String(error).split(folder).join("FOLDER");
  }
  return "no error";
}

const closed = openAt(files, "closed.db", { create: true });
console.log(failure(() => closed.exec("SELECT load_extension(" + quoted + ")")));
closed.close();
console.log(
  failure(() => {
    const database = openAt(files, "typed.db", {
      create: true,
      nativeExtensions: true
    });
    database.query("SELECT load_extension(?)", [folder + "/library.so"]);
    const row = database.query("SELECT twice(21) AS answer", [])[0];
    console.log("answer " + String(row.answer));
    database.close();
  })
);
