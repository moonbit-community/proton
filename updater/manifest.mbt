///|
/// The only manifest schema this client understands.
pub let supported_schema_version : Int32 = 3

///|
/// Number of hexadecimal characters in a SHA-256 digest.
let sha256_hex_length : Int32 = 64

///|
/// One platform's full-artifact update.
#derive(Eq, Debug)
pub struct PlatformUpdate {
  url : String
  size : Int64
  sha256_hex : String
  signature_hex : String
}

///|
pub extend PlatformUpdate with Eq::{not_equal, equal}

///|
pub extend PlatformUpdate with Debug::{to_repr}

///|
pub fn PlatformUpdate::url(self : PlatformUpdate) -> String {
  self.url
}

///|
pub fn PlatformUpdate::size(self : PlatformUpdate) -> Int64 {
  self.size
}

///|
pub fn PlatformUpdate::sha256_hex(self : PlatformUpdate) -> String {
  self.sha256_hex
}

///|
pub fn PlatformUpdate::signature_hex(self : PlatformUpdate) -> String {
  self.signature_hex
}

///|
/// A decoded update manifest.
///
/// Decoding proves the document is well formed. It proves nothing about
/// authenticity: the caller verifies the manifest signature before trusting any
/// of this, and enforces version ordering and freshness afterwards.
pub struct Manifest {
  version : Version
  published_at : Timestamp
  notes_url : String?
  platforms : Map[String, PlatformUpdate]
}

///|
pub fn Manifest::version(self : Manifest) -> Version {
  self.version
}

///|
pub fn Manifest::published_at(self : Manifest) -> Timestamp {
  self.published_at
}

///|
pub fn Manifest::notes_url(self : Manifest) -> String? {
  self.notes_url
}

///|
/// Returns the update offered for one platform identifier, if any.
pub fn Manifest::platform(
  self : Manifest,
  platform : String,
) -> PlatformUpdate? {
  self.platforms.get(platform)
}

///|
/// Returns every platform identifier this manifest offers an update for.
pub fn Manifest::platforms(self : Manifest) -> Array[String] {
  let names : Array[String] = []
  for name, _ in self.platforms {
    names.push(name)
  }
  names.sort()
  names
}

///|
/// Decodes a manifest document, retaining number tokens for exact integer fields.
pub fn Manifest::parse(text : String) -> Manifest raise ManifestError {
  // Integer fields below rely on this entry point preserving every number's repr.
  let json = @json.parse(text, preserve_number_repr=true) catch {
    _ => raise NotJson
  }
  guard json is Object(fields) else { raise NotAnObject(path="manifest") }
  for key, _ in fields {
    guard key
      is ("schema_version"
      | "version"
      | "published_at"
      | "notes_url"
      | "platforms") else {
      raise UnknownField(path="manifest.\{key}")
    }
  }
  let schema_version = required_int32(fields, "schema_version", "manifest")
  guard schema_version == supported_schema_version else {
    raise UnknownSchemaVersion(found=schema_version)
  }
  let version = match
    Version::parse(required_string(fields, "version", "manifest")) {
    Some(version) => version
    None =>
      raise InvalidField(
        path="manifest.version",
        expectation="must be major.minor.patch with no leading zeros",
      )
  }
  let published_at = match
    Timestamp::parse(required_string(fields, "published_at", "manifest")) {
    Some(timestamp) => timestamp
    None =>
      raise InvalidField(
        path="manifest.published_at",
        expectation="must be YYYY-MM-DDTHH:MM:SSZ",
      )
  }
  guard fields
    is { "notes_url"? : notes_url_json, "platforms"? : platforms_json, .. }
  let notes_url = match notes_url_json {
    None => None
    Some(String(value)) => Some(value)
    Some(_) =>
      raise InvalidField(
        path="manifest.notes_url",
        expectation="must be a string",
      )
  }
  {
    version,
    published_at,
    notes_url,
    platforms: parse_platforms(platforms_json),
  }
}

///|
fn parse_platforms(
  value : Json?,
) -> Map[String, PlatformUpdate] raise ManifestError {
  guard value is Some(entry) else {
    raise MissingField(path="manifest.platforms")
  }
  guard entry is Object(entries) else {
    raise NotAnObject(path="manifest.platforms")
  }
  let platforms : Map[String, PlatformUpdate] = Map([])
  for name, platform_json in entries {
    platforms[name] = parse_platform(
      platform_json,
      "manifest.platforms.\{name}",
    )
  }
  platforms
}

///|
fn parse_platform(
  json : Json,
  path : String,
) -> PlatformUpdate raise ManifestError {
  guard json is Object(fields) else { raise NotAnObject(path~) }
  for key, _ in fields {
    guard key is ("kind" | "url" | "size" | "sha256" | "signature") else {
      raise UnknownField(path="\{path}.\{key}")
    }
  }
  guard required_string(fields, "kind", path) is "full" else {
    raise InvalidField(path="\{path}.kind", expectation="must be \"full\"")
  }
  let url = required_string(fields, "url", path)
  guard is_https_uri(url) else {
    raise InvalidField(path="\{path}.url", expectation="must be an https URL")
  }
  let size = match fields.get("size") {
    None => raise MissingField(path="\{path}.size")
    Some(Number(_, repr~)) =>
      @string.parse_int64(repr.unwrap()[:]) catch {
        _ =>
          raise InvalidField(
            path="\{path}.size",
            expectation="must be a signed 64-bit integer",
          )
      }
    Some(_) =>
      raise InvalidField(path="\{path}.size", expectation="must be a number")
  }
  guard size > 0L else {
    raise InvalidField(path="\{path}.size", expectation="must be positive")
  }
  let sha256_hex = required_string(fields, "sha256", path)
  guard sha256_hex.length() == sha256_hex_length && is_hex(sha256_hex) else {
    raise InvalidField(
      path="\{path}.sha256",
      expectation="must be \{sha256_hex_length} hexadecimal characters",
    )
  }
  let signature_hex = required_string(fields, "signature", path)
  guard signature_hex.length() > 0 &&
    signature_hex.length() % 2 == 0 &&
    is_hex(signature_hex) else {
    raise InvalidField(
      path="\{path}.signature",
      expectation="must be an even number of hexadecimal characters",
    )
  }
  { url, size, sha256_hex, signature_hex, }
}

///|
fn required_string(
  fields : Map[String, Json],
  name : String,
  path : String,
) -> String raise ManifestError {
  match fields.get(name) {
    None => raise MissingField(path="\{path}.\{name}")
    Some(String(value)) => value
    Some(_) =>
      raise InvalidField(path="\{path}.\{name}", expectation="must be a string")
  }
}

///|
fn required_int32(
  fields : Map[String, Json],
  name : String,
  path : String,
) -> Int32 raise ManifestError {
  match fields.get(name) {
    None => raise MissingField(path="\{path}.\{name}")
    Some(Number(_, repr~)) =>
      @string.parse_int(repr.unwrap()[:]) catch {
        _ =>
          raise InvalidField(
            path="\{path}.\{name}",
            expectation="must be a signed 32-bit integer",
          )
      }
    Some(_) =>
      raise InvalidField(path="\{path}.\{name}", expectation="must be a number")
  }
}

///|
fn is_ascii_hex_digit(char : Char) -> Bool {
  char.is_ascii_digit() ||
  (char >= 'a' && char <= 'f') ||
  (char >= 'A' && char <= 'F')
}

///|
fn is_https_authority_valid(authority : StringView) -> Bool {
  guard !authority.is_empty() else { return false }
  let host_port = match authority.rev_find("@") {
    Some(index) => authority[index + 1:]
    None => authority
  }
  guard !host_port.is_empty() else { return false }
  let port = if host_port.has_prefix("[") {
    guard host_port.find("]") is Some(close) && close > 1 else { return false }
    let ipv6 = host_port[1:close]
    for char in ipv6 {
      guard is_ascii_hex_digit(char) || char == ':' || char == '.' else {
        return false
      }
    }
    let after = host_port[close + 1:]
    if after.is_empty() {
      None
    } else {
      guard after.strip_prefix(":") is Some(port) else { return false }
      Some(port)
    }
  } else {
    if host_port.contains("[") || host_port.contains("]") {
      return false
    }
    match host_port.split_once(":") {
      Some((host, port)) => {
        guard !host.is_empty() && !port.contains(":") else { return false }
        Some(port)
      }
      None => {
        guard !host_port.is_empty() else { return false }
        None
      }
    }
  }
  match port {
    None => true
    Some(port) => {
      guard !port.is_empty() else { return false }
      let mut port_number = 0
      for char in port {
        guard char.is_ascii_digit() else { return false }
        port_number = port_number * 10 + (char.to_int() - '0'.to_int())
        if port_number > 65535 {
          return false
        }
      }
      port_number >= 1
    }
  }
}

///|
fn is_https_uri(url : String) -> Bool {
  guard url.strip_prefix("https://") is Some(rest) else { return false }
  let chars : Array[Char] = rest.iter().collect()
  guard !chars.is_empty() else { return false }
  let mut i = 0
  while i < chars.length() {
    let character = chars[i]
    let code = character.to_int()
    if code <= 0x20 || code >= 0x7f {
      return false
    }
    if character is ('"' | '<' | '>' | '\\' | '^' | '`' | '{' | '|' | '}') {
      return false
    }
    if character == '%' {
      guard i + 2 < chars.length() &&
        is_ascii_hex_digit(chars[i + 1]) &&
        is_ascii_hex_digit(chars[i + 2]) else {
        return false
      }
      i += 3
      continue
    }
    i += 1
  }
  let mut authority_end = rest.length()
  for delimiter in ["/", "?", "#"] {
    if rest.find(delimiter) is Some(index) && index < authority_end {
      authority_end = index
    }
  }
  is_https_authority_valid(rest[:authority_end])
}

///|
fn is_hex(text : String) -> Bool {
  for character in text {
    let code = character.to_int()
    let digit = code >= '0'.to_int() && code <= '9'.to_int()
    let lower = code >= 'a'.to_int() && code <= 'f'.to_int()
    if !(digit || lower) {
      return false
    }
  }
  true
}
