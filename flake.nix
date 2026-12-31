{
  description = "codlustrator — Declarative multi-file 2D vector illustration and animation engine";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixpkgs-unstable";
  };

  outputs = { self, nixpkgs }:
    let
      systems = [
        "x86_64-linux"
        "aarch64-linux"
        "x86_64-darwin"
        "aarch64-darwin"
      ];
      forAllSystems = f: nixpkgs.lib.genAttrs systems (system: f nixpkgs.legacyPackages.${system});
    in
    {
      packages = forAllSystems (pkgs:
        let
          codlustrator = pkgs.clangStdenv.mkDerivation {
            pname = "codlustrator";
            version = "0.1.0";

            src = self;

            nativeBuildInputs = [
              pkgs.scons
              pkgs.makeWrapper
            ];

            dontConfigure = true;

            buildPhase = ''
              runHook preBuild
              scons mode=release -j"$NIX_BUILD_CORES"
              runHook postBuild
            '';

            installPhase = ''
              runHook preInstall
              install -Dm755 build/release/bin/codlustrator "$out/bin/codlustrator"
              wrapProgram "$out/bin/codlustrator" \
                --suffix PATH : "${pkgs.lib.makeBinPath [ pkgs.git ]}"
              runHook postInstall
            '';

            doInstallCheck = true;
            installCheckPhase = ''
              runHook preInstallCheck
              "$out/bin/codlustrator" --version
              "$out/bin/codlustrator" check --project examples/rig --strict
              runHook postInstallCheck
            '';

            meta = with pkgs.lib; {
              description = "Declarative multi-file 2D vector illustration and animation engine";
              homepage = "https://github.com/jloons/codlustrator";
              license = licenses.mit;
              mainProgram = "codlustrator";
              platforms = platforms.unix;
            };
          };
        in
        {
          default = codlustrator;
          inherit codlustrator;
        });

      apps = forAllSystems (pkgs: {
        default = {
          type = "app";
          program = "${self.packages.${pkgs.stdenv.hostPlatform.system}.default}/bin/codlustrator";
        };
      });

      devShells = forAllSystems (pkgs: {
        default = pkgs.mkShell.override { stdenv = pkgs.clangStdenv; } {
          packages = [
            pkgs.scons
            pkgs.python3
            pkgs.git
            pkgs.clang-tools
          ];
        };
      });
    };
}
