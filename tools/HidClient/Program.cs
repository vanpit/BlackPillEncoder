using HidSharp;
using System.Buffers.Binary;

const int VendorId = 0x1209;
const int ProductId = 0x0002;
const int ReportLength = 64;

if (args.Length == 0)
{
    PrintUsage();
    return 2;
}

if (args[0].Equals("list", StringComparison.OrdinalIgnoreCase))
{
    foreach (var device in DeviceList.Local.GetHidDevices(VendorId, ProductId))
    {
        byte[] reportIds = device.GetReportDescriptor().Reports
            .Select(report => report.ReportID)
            .Distinct()
            .Order()
            .ToArray();
        Console.WriteLine($"Report IDs={Convert.ToHexString(reportIds)} {device.DevicePath}");
    }
    return 0;
}

var customDevice = DeviceList.Local.GetHidDevices(VendorId, ProductId)
    .FirstOrDefault(device => device.GetReportDescriptor().OutputReports
        .Any(report => report.ReportID == 0x04));
if (customDevice is null)
{
    Console.Error.WriteLine("Custom HID collection (VID 1209, PID 0002, Output Report ID 04) not found.");
    return 1;
}
if (!customDevice.TryOpen(out HidStream stream))
{
    Console.Error.WriteLine("Unable to open the custom HID collection.");
    return 1;
}

stream.ReadTimeout = 1000;
string commandName = args[0].ToLowerInvariant();
try
{
    switch (commandName)
    {
        case "info":
            PrintDeviceInfo(await SendCommand(stream, 0x01));
            break;
        case "config":
            PrintConfig(await SendCommand(stream, 0x02));
            break;
        case "profile":
            PrintProfileResponse(await SendCommand(stream, 0x07));
            break;
        case "status":
            PrintStatus(await SendCommand(stream, 0x06));
            break;
        case "set-profile":
            if (args.Length != 2) throw new ArgumentException("Expected custom or media.");
            byte profile = ParseProfile(args[1]);
            await SendCommand(stream, 0x08, [profile]);
            Console.WriteLine($"Active profile set to {(profile == 0 ? "CUSTOM" : "MEDIA")}.");
            break;
        case "set-divider":
        case "set-media-divider":
            if (args.Length != 2) throw new ArgumentException("Expected a divider value.");
            ushort divider = ParseDivider(args[1]);
            byte[] currentConfig = await SendCommand(stream, 0x02);
            byte[] writable = currentConfig.AsSpan(4, 12).ToArray();
            BinaryPrimitives.WriteUInt16LittleEndian(
                writable.AsSpan(commandName == "set-divider" ? 0 : 2, 2), divider);
            await SendCommand(stream, 0x03, writable);
            Console.WriteLine($"{(commandName == "set-divider" ? "Resolution" : "Media resolution")} divider set to {divider}.");
            break;
        case "set-invert":
            if (args.Length != 2 || !bool.TryParse(args[1], out bool invertDirection))
                throw new ArgumentException("Expected true or false.");
            byte[] config = await SendCommand(stream, 0x02);
            byte[] writableConfig = config.AsSpan(4, 12).ToArray();
            writableConfig[4] = invertDirection ? (byte)1 : (byte)0;
            await SendCommand(stream, 0x03, writableConfig);
            await SendCommand(stream, 0x04);
            Console.WriteLine($"Encoder direction inversion set to {invertDirection} and saved.");
            break;
        case "save":
            await SendCommand(stream, 0x04);
            Console.WriteLine("Configuration saved.");
            break;
        case "reset":
            await SendCommand(stream, 0x05);
            Console.WriteLine("Factory defaults restored in RAM. Run 'save' to persist them.");
            break;
        case "position":
            PrintPosition(await SendCommand(stream, 0x09));
            break;
        case "reset-position":
            await SendCommand(stream, 0x0A);
            Console.WriteLine("Position reset.");
            break;
        case "ping":
            byte[] ping = args.Length > 1 ? Convert.FromHexString(string.Join("", args.Skip(1))) : [];
            if (ping.Length > 55) throw new ArgumentOutOfRangeException(nameof(args), "PING payload must be at most 55 bytes.");
            byte[] pong = await SendCommand(stream, 0x0B, ping);
            Console.WriteLine($"PONG {Convert.ToHexString(pong)}");
            break;
        case "watch":
            await Watch(stream);
            break;
        default:
            PrintUsage();
            return 2;
    }
}
catch (Exception exception)
{
    Console.Error.WriteLine(exception.Message);
    return 1;
}

return 0;

static byte[] CreateRequest(byte command, ushort requestId, ReadOnlySpan<byte> payload)
{
    if (payload.Length > 56) throw new ArgumentOutOfRangeException(nameof(payload));
    byte[] request = new byte[ReportLength];
    request[0] = 0x04;
    BinaryPrimitives.WriteUInt16LittleEndian(request.AsSpan(1, 2), 1);
    request[3] = command;
    BinaryPrimitives.WriteUInt16LittleEndian(request.AsSpan(4, 2), requestId);
    request[6] = (byte)payload.Length;
    payload.CopyTo(request.AsSpan(7));
    request[63] = Crc8(request.AsSpan(1, 62));
    return request;
}

static async Task<byte[]> SendCommand(HidStream stream, byte command, byte[]? payload = null)
{
    const ushort requestId = 1;
    byte[] request = CreateRequest(command, requestId, payload ?? []);
    stream.Write(request, 0, request.Length);

    byte[] report = new byte[Math.Max(ReportLength, stream.Device.GetMaxInputReportLength())];
    while (true)
    {
        int count = await stream.ReadAsync(report, 0, report.Length);
        if (count < ReportLength || report[0] != 0x03) continue;
        if (Crc8(report.AsSpan(1, 62)) != report[63])
            throw new InvalidDataException("Response CRC mismatch.");
        if (report[3] == 0x80)
        {
            Console.WriteLine($"Profile changed to {(report[8] == 0 ? "CUSTOM" : "MEDIA")}.");
            continue;
        }
        if (BinaryPrimitives.ReadUInt16LittleEndian(report.AsSpan(5, 2)) != requestId)
            continue;
        if (report[4] != 0)
            throw new InvalidOperationException($"Device returned status {report[4]}.");
        int payloadLength = report[7];
        if (payloadLength > 55) throw new InvalidDataException("Response payload length is invalid.");
        return report.AsSpan(8, payloadLength).ToArray();
    }
}

static byte Crc8(ReadOnlySpan<byte> data)
{
    byte crc = 0;
    foreach (byte value in data)
    {
        crc ^= value;
        for (int bit = 0; bit < 8; bit++)
            crc = (crc & 0x80) != 0 ? (byte)((crc << 1) ^ 0x07) : (byte)(crc << 1);
    }
    return crc;
}

static void PrintDeviceInfo(byte[] payload)
{
    if (payload.Length != 18) throw new InvalidDataException("GET_DEVICE_INFO returned an unexpected length.");
    ushort resolution = BinaryPrimitives.ReadUInt16LittleEndian(payload.AsSpan(2, 2));
    ushort flashKb = BinaryPrimitives.ReadUInt16LittleEndian(payload.AsSpan(4, 2));
    Console.WriteLine($"Firmware: {payload[0]}.{payload[1]}");
    Console.WriteLine($"Native resolution: {resolution} counts/revolution");
    Console.WriteLine($"Flash: {flashKb} KB");
    Console.WriteLine($"MCU UID: {Convert.ToHexString(payload.AsSpan(6, 12))}");
}

static void PrintConfig(byte[] payload)
{
    if (payload.Length != 16) throw new InvalidDataException("GET_CONFIG returned an unexpected length.");
    Console.WriteLine($"Protocol: {BinaryPrimitives.ReadUInt16LittleEndian(payload.AsSpan(0, 2))}");
    Console.WriteLine($"Native resolution: {BinaryPrimitives.ReadUInt16LittleEndian(payload.AsSpan(2, 2))}");
    Console.WriteLine($"Resolution divider: {BinaryPrimitives.ReadUInt16LittleEndian(payload.AsSpan(4, 2))}");
    Console.WriteLine($"Media divider: {BinaryPrimitives.ReadUInt16LittleEndian(payload.AsSpan(6, 2))}");
    Console.WriteLine($"Invert direction: {payload[8] != 0}");
    Console.WriteLine($"Report interval: {BinaryPrimitives.ReadUInt16LittleEndian(payload.AsSpan(9, 2))} ms");
    Console.WriteLine($"Custom acceleration: {payload[11] != 0}, factor {payload[12]}");
    Console.WriteLine($"Media acceleration: {payload[13] != 0}, factor {payload[14]}");
    PrintProfileValue(payload[15]);
}

static void PrintProfileResponse(byte[] payload)
{
    if (payload.Length != 1) throw new InvalidDataException("GET_ACTIVE_PROFILE returned an unexpected length.");
    PrintProfileValue(payload[0]);
}

static void PrintStatus(byte[] payload)
{
    if (payload.Length != 14) throw new InvalidDataException("GET_STATUS returned an unexpected length.");
    PrintProfileValue(payload[0]);
    Console.WriteLine($"Button: {(payload[1] == 0 ? "released" : "pressed")}");
    Console.WriteLine($"Position: {BinaryPrimitives.ReadInt64LittleEndian(payload.AsSpan(2, 8))} counts");
    Console.WriteLine($"Dropped events: {BinaryPrimitives.ReadUInt32LittleEndian(payload.AsSpan(10, 4))}");
}

static void PrintProfileValue(byte profile)
{
    if (profile > 1) throw new InvalidDataException($"Unknown profile {profile}.");
    Console.WriteLine($"Active profile: {(profile == 0 ? "CUSTOM" : "MEDIA")}");
}

static void PrintPosition(byte[] payload)
{
    if (payload.Length != 8) throw new InvalidDataException("GET_POSITION returned an unexpected length.");
    Console.WriteLine($"Position: {BinaryPrimitives.ReadInt64LittleEndian(payload)} counts");
}

static async Task Watch(HidStream stream)
{
    Console.WriteLine("Listening for encoder and profile events; press Ctrl+C to stop.");
    byte[] report = new byte[Math.Max(ReportLength, stream.Device.GetMaxInputReportLength())];
    while (true)
    {
        try
        {
            int count = await stream.ReadAsync(report, 0, report.Length);
            if (count >= 23 && report[0] == 0x01)
            {
                int raw = BinaryPrimitives.ReadInt32LittleEndian(report.AsSpan(3, 4));
                int scaled = BinaryPrimitives.ReadInt32LittleEndian(report.AsSpan(7, 4));
                long position = BinaryPrimitives.ReadInt64LittleEndian(report.AsSpan(11, 8));
                ushort rpm = BinaryPrimitives.ReadUInt16LittleEndian(report.AsSpan(19, 2));
                Console.WriteLine($"raw={raw} scaled={scaled} position={position} rpm={rpm}");
            }
            else if (count == 64 && report[0] == 0x03 && report[3] == 0x80)
            {
                Console.WriteLine($"Profile changed: {(report[8] == 0 ? "CUSTOM" : "MEDIA")}");
            }
        }
        catch (TimeoutException)
        {
        }
    }
}

static byte ParseProfile(string value) => value.ToLowerInvariant() switch
{
    "custom" => 0,
    "media" => 1,
    _ => throw new ArgumentException("Profile must be 'custom' or 'media'.")
};

static ushort ParseDivider(string value)
{
    if (!ushort.TryParse(value, out ushort divider) || divider is < 1 or > 24000)
        throw new ArgumentOutOfRangeException(nameof(value), "Divider must be 1..24000.");
    return divider;
}

static void PrintUsage()
{
    Console.WriteLine("Commands: list, info, config, profile, status, set-profile custom|media,");
    Console.WriteLine("          set-divider N, set-media-divider N, set-invert true|false, save, reset,");
    Console.WriteLine("          position, reset-position, ping [HEX...], watch");
}
