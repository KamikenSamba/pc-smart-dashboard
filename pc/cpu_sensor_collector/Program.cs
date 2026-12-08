using System.Globalization;
using System.Security.AccessControl;
using System.Security.Principal;
using LibreHardwareMonitor.Hardware;

using WindowsIdentity identity = WindowsIdentity.GetCurrent();
var administrators = new SecurityIdentifier(WellKnownSidType.BuiltinAdministratorsSid, null);
if (!new WindowsPrincipal(identity).IsInRole(administrators) || identity.User is null)
{
    Console.Error.WriteLine("The CPU collector requires an elevated token.");
    return 2;
}

bool once = args is ["--once"];
if (!once && args.Length != 0)
    return 2;

string folder = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.CommonApplicationData),
                             "PCSmartDashboard", "SensorLogs");
for (DirectoryInfo? directory = new(folder); directory is not null; directory = directory.Parent)
{
    if (!directory.Exists || directory.Attributes.HasFlag(FileAttributes.ReparsePoint))
    {
        Console.Error.WriteLine("The protected sensor-log directory is missing or redirected.");
        return 3;
    }
}

var fileSecurity = new FileSecurity();
fileSecurity.SetAccessRuleProtection(isProtected: true, preserveInheritance: false);
fileSecurity.SetOwner(administrators);
var system = new SecurityIdentifier(WellKnownSidType.LocalSystemSid, null);
fileSecurity.AddAccessRule(new FileSystemAccessRule(system, FileSystemRights.FullControl, AccessControlType.Allow));
fileSecurity.AddAccessRule(new FileSystemAccessRule(administrators, FileSystemRights.FullControl, AccessControlType.Allow));
fileSecurity.AddAccessRule(new FileSystemAccessRule(identity.User, FileSystemRights.Read | FileSystemRights.Delete,
                                                   AccessControlType.Allow));

var computer = new Computer { IsCpuEnabled = true };
computer.Open();
StreamWriter? log = null;
DateOnly logDate = default;
try
{
    using var timer = new PeriodicTimer(TimeSpan.FromSeconds(2));
    int attempts = 0;
    do
    {
        foreach (IHardware cpu in computer.Hardware)
            cpu.Update();

        ISensor? sensor = computer.Hardware.SelectMany(cpu => cpu.Sensors).FirstOrDefault(sensor =>
            sensor.SensorType == SensorType.Temperature &&
            (sensor.Name is "CPU Package" or "Core (Tctl/Tdie)" or "CPU (Tctl/Tdie)") &&
            (sensor.Identifier.ToString().StartsWith("/intelcpu/0/temperature/", StringComparison.Ordinal) ||
             sensor.Identifier.ToString().StartsWith("/amdcpu/0/temperature/", StringComparison.Ordinal)));
        if (sensor?.Value is float value && float.IsFinite(value) && value >= -50 && value <= 150)
        {
            DateTime observed = DateTime.Now;
            DateOnly day = DateOnly.FromDateTime(observed);
            if (log is null || day != logDate)
            {
                log?.Dispose();
                log = OpenDay(folder, day, sensor, fileSecurity);
                logDate = day;
            }
            log.WriteLine(observed.ToString("G", CultureInfo.InvariantCulture) + "," +
                          value.ToString("R", CultureInfo.InvariantCulture));
            if (once)
                return 0;
        }
        else if (once && ++attempts >= 4)
        {
            Console.Error.WriteLine("LibreHardwareMonitor returned no valid CPU temperature.");
            return 4;
        }
    } while (await timer.WaitForNextTickAsync());
    return 0;
}
finally
{
    log?.Dispose();
    computer.Close();
}

static StreamWriter OpenDay(string folder, DateOnly day, ISensor sensor, FileSecurity fileSecurity)
{
    string file = Path.Combine(folder, "LibreHardwareMonitorLog-" +
                               day.ToString("yyyy-MM-dd", CultureInfo.InvariantCulture) + ".csv");
    string identifiers = "," + sensor.Identifier;
    string labels = "Time,\"" + sensor.Name + "\"";
    if (File.Exists(file))
    {
        if (File.GetAttributes(file).HasFlag(FileAttributes.ReparsePoint))
            throw new IOException("The CPU sensor log is redirected.");
        using (var header = File.OpenText(file))
        {
            if (header.ReadLine() != identifiers || header.ReadLine() != labels)
                throw new IOException("The existing CPU sensor log does not match the selected sensor.");
        }
        return new StreamWriter(new FileStream(file, FileMode.Append, FileAccess.Write, FileShare.Read))
        {
            AutoFlush = true
        };
    }

    FileStream stream = new FileInfo(file).Create(FileMode.CreateNew, FileSystemRights.Write,
                                                 FileShare.Read, 4096, FileOptions.None, fileSecurity);
    var writer = new StreamWriter(stream) { AutoFlush = true };
    writer.WriteLine(identifiers);
    writer.WriteLine(labels);
    return writer;
}
