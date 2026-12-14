///|
/// The MoonBit backend that `proton_cli` builds and launches.
#derive(Eq, Debug, ToJson(fields(app_package(rename="package"))), FromJson(fields(app_package(rename="package"))))
pub(all) struct BackendConfig {
  path : String
  app_package : String
}

///|
pub extend BackendConfig with Eq::{not_equal, equal}

///|
pub extend BackendConfig with Debug::{to_repr}

///|
pub fn BackendConfig::BackendConfig(
  path : String,
  app_package : String,
) -> BackendConfig {
  { path, app_package, }
}

///|
/// Executable launched by dev and the arguments passed to it verbatim.
#derive(Eq, Debug, ToJson, FromJson)
pub(all) struct DevCommand {
  program : String
  args : Array[String]
}

///|
pub extend DevCommand with Eq::{not_equal, equal}

///|
pub extend DevCommand with Debug::{to_repr}

///|
pub extend DevCommand with ToJson::{to_json}

///|
pub extend DevCommand with @json.FromJson::{from_json}

///|
/// Frontend commands and paths needed before the application can run.
#derive(Eq, Debug, ToJson, FromJson)
pub(all) struct FrontendConfig {
  dev_url : String?
  dist : String?
  before_dev : DevCommand?
  before_build : String?
  path : String?
}

///|
pub extend FrontendConfig with Eq::{not_equal, equal}

///|
pub extend FrontendConfig with Debug::{to_repr}

///|
pub fn FrontendConfig::FrontendConfig(
  dev_url~ : String? = None,
  dist~ : String? = None,
  before_dev~ : DevCommand? = None,
  before_build~ : String? = None,
  path~ : String? = None,
) -> FrontendConfig {
  { dev_url, dist, before_dev, before_build, path, }
}

///|
#derive(Eq, Debug, ToJson, FromJson)
pub(all) struct SignConfig {
  binaries : Array[String]
}

///|
pub extend SignConfig with Eq::{not_equal, equal}

///|
pub extend SignConfig with Debug::{to_repr}

///|
pub fn SignConfig::SignConfig(binaries~ : Array[String] = []) -> SignConfig {
  { binaries: binaries.copy(), }
}

///|
#derive(Eq, Debug, ToJson, FromJson)
pub(all) struct DocumentType {
  name : String
  extensions : Array[String]
  role : String
}

///|
pub extend DocumentType with Eq::{not_equal, equal}

///|
pub extend DocumentType with Debug::{to_repr}

///|
pub fn DocumentType::DocumentType(
  name : String,
  extensions : Array[String],
  role~ : String = "Viewer",
) -> DocumentType {
  { name, extensions: extensions.copy(), role, }
}

///|
/// Package metadata, input preparation, and payloads consumed by
/// `proton_cli package`.
#derive(Eq, Debug, ToJson, FromJson)
pub(all) struct PackageConfig {
  product_name : String
  version : String
  copyright : String?
  formats : Array[String]
  icons : Array[String]
  prepare : String?
  resources : Array[String]
  sign : SignConfig?
  url_schemes : Array[String]
  document_types : Array[DocumentType]
  output : String
  minimum_system_version : String?
  nsis_install_mode : String?
  nsis_languages : Array[String]
  nsis_include : String?
}

///|
pub extend PackageConfig with Eq::{not_equal, equal}

///|
pub extend PackageConfig with Debug::{to_repr}

///|
pub fn PackageConfig::PackageConfig(
  product_name : String,
  version : String,
  copyright? : String,
  formats~ : Array[String] = [],
  icons~ : Array[String] = [],
  prepare~ : String? = None,
  resources~ : Array[String] = [],
  sign~ : SignConfig? = None,
  url_schemes~ : Array[String] = [],
  document_types~ : Array[DocumentType] = [],
  output~ : String = "dist",
  minimum_system_version~ : String? = None,
  nsis_install_mode~ : String? = None,
  nsis_languages~ : Array[String] = [],
  nsis_include~ : String? = None,
) -> PackageConfig {
  {
    product_name,
    version,
    copyright,
    formats: formats.copy(),
    icons: icons.copy(),
    prepare,
    resources: resources.copy(),
    sign,
    url_schemes: url_schemes.copy(),
    document_types: document_types.copy(),
    output,
    minimum_system_version,
    nsis_install_mode,
    nsis_languages: nsis_languages.copy(),
    nsis_include,
  }
}

///|
/// Effective host-platform configuration shared by tooling and applications.
/// Loading resolves root platform overrides; relative paths remain unchanged.
#derive(Eq, Debug)
pub(all) struct AppConfig {
  identifier : String
  backend : BackendConfig?
  frontend : FrontendConfig?
  package_config : PackageConfig?
}

///|
pub extend AppConfig with Eq::{not_equal, equal}

///|
pub extend AppConfig with Debug::{to_repr}

///|
pub fn AppConfig::AppConfig(
  identifier : String,
  backend~ : BackendConfig? = None,
  frontend~ : FrontendConfig? = None,
  package_config~ : PackageConfig? = None,
) -> AppConfig {
  { identifier, backend, frontend, package_config, }
}

///|
pub extend BackendConfig with ToJson::{to_json}

///|
pub extend BackendConfig with @json.FromJson::{from_json}

///|
pub extend FrontendConfig with ToJson::{to_json}

///|
pub extend FrontendConfig with @json.FromJson::{from_json}

///|
pub extend SignConfig with ToJson::{to_json}

///|
pub extend SignConfig with @json.FromJson::{from_json}

///|
pub extend DocumentType with ToJson::{to_json}

///|
pub extend DocumentType with @json.FromJson::{from_json}

///|
pub extend PackageConfig with ToJson::{to_json}

///|
pub extend PackageConfig with @json.FromJson::{from_json}

///|
pub extend AppConfig with ToJson::{to_json}

///|
pub extend AppConfig with @json.FromJson::{from_json}
