using System;
using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Reflection;
using System.Threading;
using System.Security.Cryptography;

internal static class VectorLinkLauncher
{
    private const string PayloadResourceName = "Vector_Link_payload.zip";

    private static void Forward(Stream source, Stream destination)
    {
        var buffer = new byte[8192];
        int count;
        while ((count = source.Read(buffer, 0, buffer.Length)) > 0)
        {
            destination.Write(buffer, 0, count);
            // A client waits for each reply before writing its next request.
            destination.Flush();
        }
    }

    private static string PayloadHash(Stream payload)
    {
        using (var sha = SHA256.Create())
        {
            var hash = sha.ComputeHash(payload);
            return BitConverter.ToString(hash).Replace("-", "").ToLowerInvariant();
        }
    }

    private static int Main(string[] args)
    {
        var assembly = Assembly.GetExecutingAssembly();
        using (var payload = assembly.GetManifestResourceStream(PayloadResourceName))
        {
            if (payload == null)
                throw new InvalidOperationException("Embedded Vector Link payload is missing.");

            var hash = PayloadHash(payload);
            payload.Position = 0;
            var root = Path.Combine(
                Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
                "Vector_Link_Package",
                hash.Substring(0, 16));
            var appPath = Path.Combine(root, "Vector_Link.exe");
            var platformPath = Path.Combine(root, "platforms", "qwindows.dll");
            var tlsPath = Path.Combine(root, "tls", "qschannelbackend.dll");

            // Several stdio clients can be the first launch after an upgrade.
            using (var gate = new Mutex(false, "Local\\VectorLink-Unpack-" + hash))
            {
                try { gate.WaitOne(); }
                catch (AbandonedMutexException) { /* Ownership transferred. */ }
                try
                {
                    if (!File.Exists(appPath) || !File.Exists(platformPath) || !File.Exists(tlsPath))
                    {
                        var staging = root + ".staging-" + Process.GetCurrentProcess().Id;
                        if (Directory.Exists(staging))
                            Directory.Delete(staging, true);
                        Directory.CreateDirectory(staging);
                        payload.Position = 0;
                        using (var archive = new ZipArchive(payload, ZipArchiveMode.Read, false))
                            archive.ExtractToDirectory(staging);
                        Directory.CreateDirectory(Path.Combine(staging, "platforms"));
                        if (!File.Exists(Path.Combine(staging, "platforms", "qwindows.dll")))
                            throw new InvalidOperationException("Embedded Qt platform plugin is missing.");
                        if (!File.Exists(Path.Combine(staging, "tls", "qschannelbackend.dll")))
                            throw new InvalidOperationException("Embedded Qt TLS plugin is missing.");
                        if (Directory.Exists(root))
                            Directory.Delete(root, true);
                        Directory.Move(staging, root);
                    }
                }
                finally { gate.ReleaseMutex(); }
            }

            var mcp = args.Length == 1 && args[0] == "--mcp";
            var startInfo = new ProcessStartInfo(appPath)
            {
                WorkingDirectory = root,
                UseShellExecute = false,
                CreateNoWindow = mcp,
                RedirectStandardInput = mcp,
                RedirectStandardOutput = mcp
            };
            if (args != null && args.Length > 0)
            {
                for (int i = 0; i < args.Length; i++)
                {
                    var arg = args[i] ?? string.Empty;
                    var quoted = "\"" + arg.Replace("\"", "\\\"") + "\"";
                    startInfo.Arguments = i == 0 ? quoted : (startInfo.Arguments + " " + quoted);
                }
            }
            var outerLocation = assembly.Location;
            if (!string.IsNullOrEmpty(outerLocation))
                startInfo.EnvironmentVariables["VECTOR_LINK_LAUNCHER_EXE"] = outerLocation;
            startInfo.EnvironmentVariables["VECTOR_LINK_LAUNCHER_PID"] =
                Process.GetCurrentProcess().Id.ToString();

            using (var app = Process.Start(startInfo))
            {
                if (app == null)
                    throw new InvalidOperationException("Could not start Vector Link.");
                if (mcp)
                {
                    // WinExe has no console. Preserve raw bytes, partial lines and EOF.
                    var input = app.StandardInput.BaseStream;
                    var reader = new Thread(delegate()
                    {
                        try { Forward(Console.OpenStandardInput(), input); }
                        catch (IOException) { }
                        catch (ObjectDisposedException) { }
                        finally { input.Dispose(); }
                    });
                    reader.IsBackground = true;
                    reader.Start();
                    try { Forward(app.StandardOutput.BaseStream, Console.OpenStandardOutput()); }
                    catch (IOException) { input.Dispose(); }
                }
                app.WaitForExit();
                return app.ExitCode;
            }
        }
    }
}
