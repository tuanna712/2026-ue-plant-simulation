using System.IO;
using UnrealBuildTool;

/** Static libzmq 4.3.5 (MPL-2.0, see LICENSE), built by build_mac.sh; no CURVE, so no libsodium. */
public class zmq : ModuleRules
{
	public zmq(ReadOnlyTargetRules Target) : base(Target)
	{
		Type = ModuleType.External;
		PublicSystemIncludePaths.Add(Path.Combine(ModuleDirectory, "include"));
		PublicDefinitions.Add("ZMQ_STATIC=1");

		if (Target.Platform == UnrealTargetPlatform.Mac)
		{
			PublicAdditionalLibraries.Add(Path.Combine(ModuleDirectory, "lib", "Mac", "libzmq.a"));
		}
		else
		{
			// Linux / Win64 builds come with the target workstation (phase D): add lib/<Platform>/ here.
			throw new BuildException("zmq: no prebuilt libzmq for " + Target.Platform + " in " + ModuleDirectory);
		}
	}
}
