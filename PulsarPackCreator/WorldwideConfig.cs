using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text.Json;
using System.Text.Json.Serialization;
using System.Text.RegularExpressions;

namespace Pulsar_Pack_Creator;

public enum RatingType { VR, BR, RetroCR, CustomCR, VanillaCR }
public enum RoyaleLaps { Normal, OneAndAHalf, Double }
public enum TrackPool { Retro, Custom, Regular, All, Battle }
public enum ItemRule { Normal, Random, Rain, Storm, None }
public enum TransmissionRule { Free, Inside, Outside, Vanilla }
public enum KnockoutRule { Off, Race, Lap, Royale }

public class WorldwideGroup
{
    public string Name { get; set; }
    public uint LabelBmg { get; set; }
    public string Slots { get; set; }
    public override string ToString() => Name ?? "New group";
}

public class WorldwideMode
{
    public string Name { get; set; }
    public string Group { get; set; }
    public RatingType Rating { get; set; }
    public byte Region { get; set; }
    public bool DefaultLogin { get; set; }
    public bool FriendLaunch { get; set; }
    public string CountKey { get; set; }
    public uint LabelBmg { get; set; }
    public uint DescriptionBmg { get; set; }
    public uint SearchBmg { get; set; }
    public uint PlayingBmg { get; set; }
    public uint LaunchBmg { get; set; }
    public string FriendColorRGBA { get; set; }
    public TrackPool Tracks { get; set; }
    public byte Chance100 { get; set; }
    public byte Chance150 { get; set; }
    public byte ChanceMirror { get; set; }
    public bool Force200 { get; set; }
    public bool OnlineTT { get; set; }
    public bool Vanilla { get; set; }
    public bool FreeForAll { get; set; }
    public bool Elimination { get; set; }
    public KnockoutRule Knockout { get; set; }
    public byte RoyaleBalloons { get; set; }
    public RoyaleLaps LapMultiplier { get; set; }
    public bool FinalRound { get; set; }
    public bool ChangeCombo { get; set; }
    public bool Feather { get; set; }
    public bool NormalThunderCloud { get; set; }
    public TransmissionRule Transmission { get; set; }
    public bool NoBrakeDrift { get; set; }
    public bool NoUMTs { get; set; }
    public bool NoHybridDrift { get; set; }
    public ItemRule Items { get; set; }
    public bool AllItemsCanLand { get; set; }
    public bool FastRespawn { get; set; }
    public uint ItemMask { get; set; }
    public uint CharacterMask { get; set; }
    public ushort LightVehicles { get; set; }
    public ushort MediumVehicles { get; set; }
    public ushort HeavyVehicles { get; set; }
    public byte BonusOrder { get; set; }
    public bool LowRoomPenalty { get; set; }
    public uint RatingGap { get; set; }
    public uint RoomCeiling { get; set; }
    public decimal GainFactor { get; set; }
    public override string ToString() => $"{Name}  [{Region}]";
}

public class WorldwideConfig
{
    public int Version { get; set; } = 1;
    public uint CRLabelBmg { get; set; }
    [JsonIgnore] public bool Competitive { get; private set; }
    public uint VRLabelBmg { get; set; }
    public uint BRLabelBmg { get; set; }
    public string GroupSlots { get; set; }
    public byte BonusDays { get; set; }
    public byte PeriodWeeks { get; set; }
    public byte WeekOffset { get; set; }
    public decimal BonusFactor { get; set; }
    public string CountUrl { get; set; }
    public List<WorldwideGroup> Groups { get; set; } = new();
    public List<WorldwideMode> Modes { get; set; } = new();

    static readonly JsonSerializerOptions Options = new() {
        WriteIndented = true, Converters = { new JsonStringEnumConverter(null, false) }
    };

    static void Check(bool valid, string error)
    {
        if (!valid) throw new InvalidDataException(error);
    }

    static readonly string[] PublicSettings = { "VRLabelBmg", "BRLabelBmg", "GroupSlots", "BonusDays", "PeriodWeeks", "WeekOffset", "BonusFactor" };
    static readonly string[] PublicRules = { "FriendLaunch", "LaunchBmg", "BonusOrder", "LowRoomPenalty", "RatingGap", "RoomCeiling", "GainFactor" };

    static void CheckFields<T>(JsonElement obj, params string[] excluded)
    {
        var fields = typeof(T).GetProperties().Where(p => p.SetMethod?.IsPublic == true).Select(p => p.Name).Except(excluded).ToHashSet();
        foreach (var field in obj.EnumerateObject())
            Check(fields.Remove(field.Name), $"Unknown or duplicate field {field.Name}");
        Check(fields.Count == 0, "Missing fields: " + string.Join(", ", fields));
    }

    public static WorldwideConfig Open(string path)
    {
        using var doc = JsonDocument.Parse(File.ReadAllBytes(path));
        var root = doc.RootElement;
        bool competitive = root.TryGetProperty("CRLabelBmg", out _);
        CheckFields<WorldwideConfig>(root, competitive ? PublicSettings : new[] { "CRLabelBmg" });
        foreach (var group in root.GetProperty("Groups").EnumerateArray()) CheckFields<WorldwideGroup>(group);
        foreach (var mode in root.GetProperty("Modes").EnumerateArray()) CheckFields<WorldwideMode>(mode, competitive ? PublicRules : Array.Empty<string>());
        var config = root.Deserialize<WorldwideConfig>(Options);
        config.Competitive = competitive;
        config.Validate();
        return config;
    }

    public void Save(string path)
    {
        Validate();
        var root = JsonSerializer.SerializeToNode(this, Options).AsObject();
        if (Competitive)
        {
            foreach (string key in PublicSettings) root.Remove(key);
            foreach (var mode in root["Modes"].AsArray())
                foreach (string key in PublicRules) mode.AsObject().Remove(key);
        }
        else root.Remove(nameof(CRLabelBmg));
        File.WriteAllText(path, root.ToJsonString(Options) + "\n");
    }

    static void ValidateSlots(string slots, string name, bool allowBase)
    {
        var list = (slots ?? "").Split(',');
        Check(list.Length <= 3 && list.Distinct().Count() == list.Length &&
            list.All(s => (allowBase && s == "Base") || Regex.IsMatch(s, @"\A[a-zA-Z0-9_-]{1,48}:[a-zA-Z0-9_-]{1,48}\z")),
            name + " needs one to three distinct layout:variant slots.");
    }

    public void Validate()
    {
        Check(Version == 1, "Unsupported worldwide configuration version.");
        if (Competitive)
        {
            Check(CRLabelBmg != 0, "Missing CR label ID.");
            Check(Groups.Count == 1, "Competitive VS opens a single group directly.");
            Check(Modes.Select(m => m.Rating).Distinct().Count() == Modes.Count, "Each competitive mode needs a unique CR ID.");
        }
        else
        {
            Check(VRLabelBmg != 0 && BRLabelBmg != 0, "Missing rating label IDs.");
            ValidateSlots(GroupSlots, "Group menu", false);
            Check(PeriodWeeks > WeekOffset && BonusDays <= 127 && BonusFactor >= 1 && BonusFactor <= 2.5m, "Invalid bonus schedule or factor.");
        }
        Check(Uri.TryCreate(CountUrl, UriKind.Absolute, out var url) && (url.Scheme == "http" || url.Scheme == "https") &&
            url.AbsoluteUri == CountUrl, "Invalid player count URL.");
        Check(Groups.Count > 0 && Groups.Select(g => g.Name).Distinct().Count() == Groups.Count, "Group names must be unique.");
        foreach (var g in Groups)
        {
            Check(!string.IsNullOrWhiteSpace(g.Name) && g.LabelBmg != 0 && Modes.Any(m => m.Group == g.Name), $"Missing name, BMG or modes for group {g.Name}.");
            ValidateSlots(g.Slots, g.Name, true);
        }
        Check(Modes.Count(m => m.DefaultLogin) == 1, "Choose exactly one default login mode.");
        var regions = new HashSet<byte>();
        var rotation = new HashSet<byte>();
        foreach (var m in Modes)
        {
            void Require(bool ok, string error) => Check(ok, $"{m}: {error}");
            Require(!string.IsNullOrWhiteSpace(m.Name) && Groups.Any(g => g.Name == m.Group), "Missing name or group.");
            Require(m.Region != 255 && regions.Add(m.Region), "Region must be unique and between 0 and 254.");
            Require(m.LabelBmg != 0 && m.DescriptionBmg != 0 && (!m.FriendLaunch || m.LaunchBmg != 0), "Missing required BMG ID.");
            Require(Regex.IsMatch(m.FriendColorRGBA ?? "", @"\A[0-9a-fA-F]{8}\z"), "Use eight hex digits for RGBA.");
            Require(Regex.IsMatch(m.CountKey?.Replace("{region}", m.Region.ToString()) ?? "", @"\A[a-zA-Z0-9_-]{1,64}\z"), "Invalid count key.");
            Require(m.Chance100 + m.Chance150 + m.ChanceMirror == 100, "Engine probabilities must total 100.");
            bool battle = m.Tracks == TrackPool.Battle;
            Require(Competitive == (m.Rating is RatingType.RetroCR or RatingType.CustomCR or RatingType.VanillaCR), "Choose a rating valid for this configuration.");
            if (Competitive)
            {
                Require(!battle && m.Knockout == KnockoutRule.Off, "Competitive GP requires VS without knockout.");
                Require(!m.FriendLaunch && !m.LowRoomPenalty && m.BonusOrder == 0, "Competitive modes cannot use friend launches or VR bonuses.");
            }
            Require(!battle || (!m.Force200 && !m.OnlineTT && m.Knockout == KnockoutRule.Off), "Battle cannot use racing rules.");
            Require(battle || !(m.FreeForAll || m.Elimination), "FFA and elimination require battle.");
            Require(!m.Elimination || m.FreeForAll, "Elimination requires FFA.");
            Require(!m.Vanilla || (m.Tracks == TrackPool.Regular && !m.Force200 && !m.OnlineTT && m.Knockout == KnockoutRule.Off &&
                m.Items == ItemRule.Normal && !m.FastRespawn && !m.AllItemsCanLand && m.Transmission == TransmissionRule.Free &&
                m.CharacterMask == 0x7ffffff && m.LightVehicles == 4095 && m.MediumVehicles == 4095 && m.HeavyVehicles == 4095 &&
                m.ItemMask == 0x7ffff && !m.NoBrakeDrift && !m.NoUMTs && !m.NoHybridDrift), "Vanilla requires regular tracks and unmodified rules.");
            Require(m.RoyaleBalloons is >= 1 and <= 4 && (m.Knockout == KnockoutRule.Royale || (m.RoyaleBalloons == 1 && m.LapMultiplier == RoyaleLaps.Normal)), "Balloon and lap settings require Battle Royale.");
            Require(!m.FinalRound || m.Knockout == KnockoutRule.Race, "Final round requires race KO.");
            Require(m.OnlineTT || !(m.Feather || m.ChangeCombo), "Feather and combo changes require Online TT.");
            Require(!m.OnlineTT || (m.Knockout != KnockoutRule.Royale && m.Items == ItemRule.Normal), "Online TT cannot use Battle Royale or item modifiers.");
            Require(!m.Force200 || !m.NoBrakeDrift, "200cc requires brake drift.");
            Require(m.Rating == RatingType.VR || !m.LowRoomPenalty, "Low-room penalties require VR.");
            Require(m.ItemMask is > 0 and <= 0x7ffff && m.CharacterMask is > 0 and <= 0x7ffffff &&
                new[] { m.LightVehicles, m.MediumVehicles, m.HeavyVehicles }.All(v => v is > 0 and <= 4095), "Invalid item, character or vehicle mask.");
            Require(m.BonusOrder == 0 || rotation.Add(m.BonusOrder), "Duplicate bonus rotation position.");
            Require(m.GainFactor is >= 0 and <= 1 && m.RatingGap <= 1000000 && m.RoomCeiling <= 1000000, "Invalid rating penalty.");
        }
    }
}
