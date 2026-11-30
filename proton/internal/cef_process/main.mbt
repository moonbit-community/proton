///|
extern "C" fn link_anchor() = "proton_cef_process_link_anchor"

///|
fn main raise {
  link_anchor()
  match @native.execute_process(config=@native.RuntimeConfig::bundled()) {
    SubprocessHandled(exit_code) => @env.exit(exit_code)
    MainProcess => abort("cef_process must be launched by CEF")
  }
}
