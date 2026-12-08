///|
extern "C" fn profile_storage_sessions_test() -> Int32 = "proton_test_profile_storage_sessions"

///|
test "profile storage session cleanup enforces resolved root containment and reports removal errors" {
  @ffi.link_runtime()
  assert_eq(profile_storage_sessions_test(), 0)
}
