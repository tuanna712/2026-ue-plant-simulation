using System.IO;
using UnrealBuildTool;

/**
 * Static libzmq 4.3.5 (MPL-2.0, see LICENSE); no CURVE, so no libsodium. One prebuilt library per platform in
 * lib/<Mac|Win64|Linux>/, made by build_mac.sh, build_windows.ps1 or build_linux.sh next to this file and committed
 * (Git LFS), so only the first person on a platform builds it.
 */
public class zmq : ModuleRules
{
	public zmq(ReadOnlyTargetRules Target) : base(Target)
	{
		Type = ModuleType.External;
		PublicSystemIncludePaths.Add(Path.Combine(ModuleDirectory, "include"));
		PublicDefinitions.Add("ZMQ_STATIC=1");

		string Library;
		string Script;
		if (Target.Platform == UnrealTargetPlatform.Mac)
		{
			Library = Path.Combine(ModuleDirectory, "lib", "Mac", "libzmq.a");
			Script = "build_mac.sh";
		}
		else if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			Library = Path.Combine(ModuleDirectory, "lib", "Win64", "libzmq.lib");
			Script = "build_windows.ps1";
			// libzmq's own Windows dependencies (sockets, interface list, crypto random).
			PublicSystemLibraries.AddRange(new[] { "ws2_32.lib", "iphlpapi.lib", "advapi32.lib" });
		}
		else if (Target.Platform == UnrealTargetPlatform.Linux)
		{
			Library = Path.Combine(ModuleDirectory, "lib", "Linux", "libzmq.a");
			Script = "build_linux.sh";
			PublicSystemLibraries.Add("pthread");
		}
		else
		{
			throw new BuildException("zmq: no libzmq build for " + Target.Platform + "; add one like build_mac.sh in " + ModuleDirectory);
		}

		// A file of a few hundred bytes is a Git LFS pointer: the library was not downloaded.
		if (!File.Exists(Library) || new FileInfo(Library).Length < 1024)
		{
			throw new BuildException("zmq: " + Library + " is missing (or is a Git LFS pointer: run 'git lfs pull'). " +
				"Build it once with " + Path.Combine(ModuleDirectory, Script) + " and commit it; see the README, 'Set up on your machine'.");
		}
		PublicAdditionalLibraries.Add(Library);
	}
}
