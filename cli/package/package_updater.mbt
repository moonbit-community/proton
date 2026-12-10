///|
/// An update manifest fragment could not be produced.
#derive(Eq)
pub(all) suberror UpdaterMetadataError {
  NoDistributableArtifact
  UnreadableArtifact(path~ : String, detail~ : String)
  InvalidBaseUrl(url~ : String)
  MissingPublishedAt
  UndecodableFragment(detail~ : String)
}

///|
pub extend UpdaterMetadataError with Eq::{not_equal, equal}

///|
pub extend UpdaterMetadataError with Show::{to_string, output}

///|
priv enum UpdatePlatform {
  Macos
  Windows
  Linux
}

///|
fn update_platform_of(platform : String) -> UpdatePlatform? {
  if platform.has_prefix("darwin-") {
    Some(Macos)
  } else if platform.has_prefix("win32-") {
    Some(Windows)
  } else if platform.has_prefix("linux-") {
    Some(Linux)
  } else {
    None
  }
}

///|
pub fn UpdaterMetadataError::message(self : UpdaterMetadataError) -> String {
  match self {
    NoDistributableArtifact =>
      (
        $|no distributable artifact to describe
        $|
        $|An update is downloaded as a single file, so the manifest fragment
        $|needs an installable artifact: zip on macOS, nsis on
        $|Windows, appimage on Linux. A staged app directory cannot be fetched.
      )
    UnreadableArtifact(path~, detail~) => "cannot read \{path}: \{detail}"
    InvalidBaseUrl(url~) => "updater base URL must begin with https://: \{url}"
    MissingPublishedAt =>
      (
        $|--updater-published-at is required with --updater-base-url
        $|
        $|The instant is supplied rather than read from the clock so that a
        $|release is reproducible. Use UTC, to the second:
        $|
        $|  --updater-published-at "$(date -u +%Y-%m-%dT%H:%M:%SZ)"
      )
    UndecodableFragment(detail~) =>
      "the emitted manifest fragment does not decode: \{detail}"
  }
}

///|
fn path_basename(path : String) -> String {
  let native_path : @path.Path = path
  native_path.basename().to_owned()
}

///|
async fn write_updater_file(path : String, text : String) -> Unit {
  @async_fs.write_text(path, text, create_mode=CreateOrTruncate)
}

///|
impl Show for UpdaterMetadataError with fn output(self, logger) {
  logger.write_string(self.message())
}

///|
/// Returns the SHA-256 and byte length of a file, from one pass over it.
///
/// A packaged application reaches hundreds of megabytes, so the digest is
/// accumulated a megabyte at a time rather than the file being read into
/// memory. The length is counted from the same pass, so the two values cannot
/// describe different states of the file.
async fn artifact_digest_and_size(
  path : String,
) -> (String, Int64) raise UpdaterMetadataError {
  let file = @async_fs.open(path, mode=ReadOnly) catch {
    error => raise UnreadableArtifact(path~, detail=@debug.render(Repr(error)))
  }
  defer file.close()
  let hasher = @crypto.SHA256::new()
  let buffer = FixedArray::make(1024 * 1024, b'\x00')
  let mut size = 0L
  for ;; {
    let read = file.read_into(buffer.mut_view()) catch {
      error =>
        raise UnreadableArtifact(path~, detail=@debug.render(Repr(error)))
    }
    if read <= 0 {
      break
    }
    hasher.update(buffer.unsafe_reinterpret_as_bytes()[:read])
    size = size + read.to_int64()
  }
  (@crypto.bytes_to_hex_string(hasher.finalize()), size)
}

///|
/// Returns the artifact an update would download.
///
/// Always exactly one file, so a staged directory is never a candidate. Where
/// a host builds more than one candidate the tie is broken by what the apply
/// path wants: on Windows the installer, because applying an update re-runs
/// it; on macOS only the app zip matches the native archive installer.
fn updater_artifact_path(
  artifacts : Array[String],
  platform : String,
) -> String? {
  let first_with_suffix = fn(suffix : String) -> String? {
    for artifact in artifacts {
      if artifact.to_lower().has_suffix(suffix) {
        return Some(artifact)
      }
    }
    None
  }
  match update_platform_of(platform) {
    Some(Macos) => first_with_suffix(".app.zip")
    Some(Windows) => first_with_suffix("-setup.exe")
    Some(Linux) => first_with_suffix(".appimage")
    None => None
  }
}

///|
fn hex_digit_upper(nibble : Int32) -> Char {
  if nibble < 10 {
    Int32::unsafe_to_char('0'.to_int() + nibble)
  } else {
    Int32::unsafe_to_char('A'.to_int() + (nibble - 10))
  }
}

///|
/// Percent-encodes a filename as a single RFC 3986 URI path segment so spaces,
/// non-ASCII UTF-8 bytes, and reserved characters such as `#` or `?` produce a
/// valid request target.
fn encode_uri_path_segment(name : String) -> String {
  let builder = StringBuilder()
  for byte in @utf8.encode(name) {
    let code = byte.to_int()
    let unreserved = (code >= 'A'.to_int() && code <= 'Z'.to_int()) ||
      (code >= 'a'.to_int() && code <= 'z'.to_int()) ||
      (code >= '0'.to_int() && code <= '9'.to_int()) ||
      code == '-'.to_int() ||
      code == '.'.to_int() ||
      code == '_'.to_int() ||
      code == '~'.to_int()
    if unreserved {
      builder.write_char(Int32::unsafe_to_char(code))
    } else {
      builder.write_char('%')
      builder.write_char(hex_digit_upper((code >> 4) & 0x0f))
      builder.write_char(hex_digit_upper(code & 0x0f))
    }
  }
  builder.to_string()
}

///|
fn shell_display_arg(value : String) -> String {
  if value == "" {
    return "''"
  }
  let mut bare_safe = true
  for char in value {
    let safe = char.is_ascii_alphabetic() ||
      char.is_ascii_digit() ||
      char is ('.' | '_' | '-' | '+' | ':' | '/')
    if !safe {
      bare_safe = false
      break
    }
  }
  if bare_safe {
    value
  } else {
    "'" + value.replace_all(old="'", new="'\\''") + "'"
  }
}

///|
/// Builds the manifest fragment for the platform that was just packaged.
///
/// The `signature` field is written empty on purpose. Producing it requires the
/// private key, which belongs to the developer and never to this tool; the
/// caller is told which OpenSSL command fills it in.
fn updater_fragment_json(
  platform : String,
  version : String,
  published_at : String,
  url : String,
  size : Int64,
  sha256 : String,
) -> String {
  let platform_json = Json::string(platform).stringify()
  let version_json = Json::string(version).stringify()
  let published_at_json = Json::string(published_at).stringify()
  let url_json = Json::string(url).stringify()
  let sha256_json = Json::string(sha256).stringify()
  let builder = StringBuilder()
  builder <+
    $|{
    $|  "schema_version": 3,
    $|  "version": \{version_json},
    $|  "published_at": \{published_at_json},
    $|  "platforms": {
    $|    \{platform_json}: {
    $|      "kind": "full",
    $|      "url": \{url_json},
    $|      "size": \{size},
    $|      "sha256": \{sha256_json},
    $|      "signature": ""
    $|    }
    $|  }
    $|}
    $|
  builder.to_string()
}

///|
/// Writes update metadata beside the packaged artifacts.
///
/// Two files are produced: the artifact digest, and a manifest fragment with
/// every field except the signature. Signing is a separate step the developer
/// runs with their own key, so this command stops exactly where secret material
/// would otherwise be required.
async fn write_updater_metadata(
  plan : PackagePlan,
  artifacts : Array[String],
  platform : String,
  base_url : String,
  published_at : String,
) -> Unit raise UpdaterMetadataError {
  guard base_url.has_prefix("https://") else {
    raise InvalidBaseUrl(url=base_url)
  }
  let artifact = match updater_artifact_path(artifacts, platform) {
    Some(path) => path
    None => raise NoDistributableArtifact
  }
  let name = path_basename(artifact)
  let encoded_name = encode_uri_path_segment(name)
  let (sha256, size) = artifact_digest_and_size(artifact)
  let trimmed = base_url.trim_end(chars="/").to_owned()
  let fragment = updater_fragment_json(
    platform,
    plan.version,
    published_at,
    "\{trimmed}/\{encoded_name}",
    size,
    sha256,
  )
  verify_fragment_decodes(fragment)
  let digest_path = "\{artifact}.sha256"
  let fragment_path = @fsutil.resolve_path(
    plan.output,
    "latest-\{platform}.json",
  )
  write_updater_file(digest_path, "\{sha256}  \{name}\n") catch {
    error =>
      raise UnreadableArtifact(
        path=digest_path,
        detail=@debug.render(Repr(error)),
      )
  }
  write_updater_file(fragment_path, fragment) catch {
    error =>
      raise UnreadableArtifact(
        path=fragment_path,
        detail=@debug.render(Repr(error)),
      )
  }
  println("Wrote artifact digest: \{digest_path}")
  println("Wrote manifest fragment: \{fragment_path}")
  println(updater_signing_hint(name))
}

///|
fn updater_signing_hint(name : String) -> String {
  let shell_artifact = shell_display_arg("./\{name}")
  let shell_sig = shell_display_arg("./\{name}.sig")
  (
    $|
    $|Sign the artifact with your own key, then paste the hexadecimal
    $|signature into the fragment's "signature" field:
    $|
    $|  openssl dgst -sha256 -sign updater.pem -out \{shell_sig} \{shell_artifact}
    $|  xxd -p -c 1024 \{shell_sig}
  )
}

///|
/// A signature that is syntactically valid but obviously not real.
///
/// The emitted fragment carries an empty signature, which the decoder rejects
/// by design. Substituting this placeholder lets every other field be decoded
/// with the same parser the runtime uses, so a malformed version, platform
/// identifier, URL, or digest fails at package time instead of at every
/// installation.
let placeholder_signature : String = "00"

///|
/// Decodes the emitted fragment to prove the runtime will be able to read it.
fn verify_fragment_decodes(
  fragment : String,
) -> Unit raise UpdaterMetadataError {
  let probe = fragment.replace(
    old="\"signature\": \"\"",
    new="\"signature\": \"\{placeholder_signature}\"",
  )
  let _ = @updater.Manifest::parse(probe) catch {
    error => raise UndecodableFragment(detail=error.message())
  }
}
