use std::{env, path::PathBuf, process::{self, Command}};

fn main() -> std::io::Result<()> {
    let executable = env::current_exe()?;
    let archiver = executable.file_stem().and_then(|name| name.to_str()) == Some("arm-ar");
    let zig_path = PathBuf::from(env!("SCHEMA_KEY37_ZIG"));
    let mut zig = Command::new(zig_path);
    if archiver {
        zig.arg("ar");
    } else {
        zig.args(["cc", "-target", "arm-linux-gnueabihf.2.31", "-mcpu=cortex_a17"]);
    }
    // cc-rs adds a Clang target spelling. Zig already has the target above.
    let arguments = env::args_os()
        .skip(1)
        .filter(|arg| archiver || !arg.to_string_lossy().starts_with("--target="));
    process::exit(zig.args(arguments).status()?.code().unwrap_or(1));
}
