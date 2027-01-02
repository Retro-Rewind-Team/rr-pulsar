using System;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.Json;
using Pulsar_Pack_Creator;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
try
{
    var c = WorldwideConfig.Open(args[0]);
    var comp = WorldwideConfig.Open(args[1]);
    if (c.Competitive || !comp.Competitive)
        throw new InvalidDataException("Expected public WWConfig.pul and competitive CompConfig.pul.");
    foreach (var mode in comp.Modes)
        if (c.Modes.Any(m => m.Region == mode.Region))
            throw new InvalidDataException($"Competitive region {mode.Region} is also used by WWConfig.pul.");
    var groups = c.Groups.Concat(comp.Groups).ToList();
    var modes = c.Groups.SelectMany(g => c.Modes.Where(m => m.Group == g.Name)).Concat(comp.Modes);
    var output = new StringBuilder();
    void Line(string line) => output.AppendLine(line);
    string Quote(string s) => JsonSerializer.Serialize(s);
    string Slots(string list) => string.Join(", ", list.Split(',').Select(slot =>
        slot == "Base" ? "{0,0}" : "{" + string.Join(",", slot.Split(':').Select(Quote)) + "}"));
    string Bits(params (bool enabled, string flag)[] flags) => "0u" +
        string.Concat(flags.Where(x => x.enabled).Select(x => $" | (1u << PULSAR_{x.flag})"));

    Line($"const u8 defaultRegion = {c.Modes.Single(m => m.DefaultLogin).Region};");
    Line($"const u8 compDefaultRegion = {comp.Modes.Single(m => m.DefaultLogin).Region};");
    Line($"const u32 crLabel = {comp.CRLabelBmg};");
    Line($"const char compCountUrl[] = {Quote(comp.CountUrl)};");
    Line($"const char countUrl[] = {Quote(c.CountUrl)};");
    Line($"const u32 vrLabel = {c.VRLabelBmg}, brLabel = {c.BRLabelBmg};");
    Line($"const float bonusFactor = {c.BonusFactor:0.0########}f;");
    Line($"const u32 bonusDays = {c.BonusDays}, periodWeeks = {c.PeriodWeeks}, weekOffset = {c.WeekOffset};");
    var rotation = c.Modes.Where(m => m.BonusOrder > 0).OrderBy(m => m.BonusOrder).Select(m => m.Region).ToArray();
    Line($"const u32 rotationCount = {rotation.Length};");
    Line("const u8 rotation[] = {" + string.Join(",", rotation.Append(byte.MaxValue)) + "};");
    Line("const Slot groupSlots[] = {" + Slots(c.GroupSlots) + "};");
    Line($"const u32 groupSlotCount = {c.GroupSlots.Split(',').Length};");
    Line($"const u32 publicGroupCount = {c.Groups.Count}, modeCount = {c.Modes.Count + comp.Modes.Count};");
    var slots = groups.SelectMany(g => g.Slots.Split(',')).Where(s => s != "Base").Distinct().ToList();
    Line($"const u32 modeSlotCount = {slots.Count};");
    Line("const Slot modeSlots[] = {" + (slots.Count == 0 ? "{0,0}" : Slots(string.Join(",", slots))) + "};");
    Line("const Group groups[] = {");
    int offset = 0;
    foreach (var g in groups)
    {
        int count = g == comp.Groups[0] ? comp.Modes.Count : c.Modes.Count(m => m.Group == g.Name);
        string indices = string.Join(",", g.Slots.Split(',').Select(s => slots.IndexOf(s) + 1));
        Line($"    {{{g.LabelBmg}, {offset}, {count}, {g.Slots.Split(',').Length}, {{{indices}}}}},");
        offset += count;
    }
    Line("};");
    Line("const Mode modes[] = {");
    foreach (var m in modes)
    {
        string cr = m.Rating switch {
            RatingType.RetroCR => "MODE_RETRO", RatingType.CustomCR => "MODE_CUSTOM",
            RatingType.VanillaCR => "MODE_VANILLA", _ => "MODE_COUNT"
        };
        string flags = Bits((m.Tracks == TrackPool.Retro,"RETROS"), (m.Tracks == TrackPool.Custom,"CTS"),
            (m.Tracks == TrackPool.Regular,"REGS"), (m.Tracks == TrackPool.All,"ALL"),
            (m.OnlineTT,"MODE_OTT"), (m.Feather,"FEATHER"), (!m.NoUMTs && !m.Vanilla,"UMTS"), (m.NormalThunderCloud,"THUNDERCLOUD"),
            (m.ChangeCombo,"CHANGECOMBO"), (m.FinalRound,"KOFINAL"), (m.Force200,"200_WW"), (m.FreeForAll,"FFA"), (m.Elimination,"ELIMINATION"),
            (m.Knockout == KnockoutRule.Race,"MODE_KO"), (m.Knockout == KnockoutRule.Lap,"MODE_LAPKO"),
            (m.CharacterMask != 0x7ffffff,"CHARRESTRICT"), ((m.LightVehicles & m.MediumVehicles & m.HeavyVehicles) != 4095,"VEHICLERESTRICT"));
        string flags2 = Bits((m.Items == ItemRule.Random,"ITEMMODERANDOM"), (m.Items == ItemRule.Rain,"ITEMMODERAIN"),
            (m.Items == ItemRule.Storm,"ITEMMODESTORM"), (m.Items == ItemRule.None,"ITEMMODENONE"),
            (m.AllItemsCanLand,"ALLITEMSCANLAND"), (m.FastRespawn,"ITEMBOXRESPAWN"),
            (m.Transmission == TransmissionRule.Inside,"TRANSMISSIONINSIDE"), (m.Transmission == TransmissionRule.Outside,"TRANSMISSIONOUTSIDE"),
            (m.Transmission == TransmissionRule.Vanilla,"TRANSMISSIONVANILLA"), (m.NoBrakeDrift,"NOBRAKEDRIFT"), (m.NoUMTs,"NOUMTS"),
            (m.NoHybridDrift,"NOHYBRIDDRIFT"), (m.Knockout == KnockoutRule.Royale,"MODE_BATTLEROYALE"),
            (m.LapMultiplier == RoyaleLaps.OneAndAHalf,"KOROYALE_LAPS_1_5X"), (m.LapMultiplier == RoyaleLaps.Double,"KOROYALE_LAPS_2_0X"),
            (m.RoyaleBalloons > 1,"KOPERRACE_" + m.RoyaleBalloons));
        Line($"    {{{m.Region}, {m.Chance100}, {m.Chance150}, {Convert.ToInt32(m.Tracks == TrackPool.Battle)}, {Convert.ToInt32(m.Vanilla)}, {Convert.ToInt32(m.Rating == RatingType.BR)}, CompRating::{cr}, " +
            $"{m.LabelBmg}, {m.DescriptionBmg}, {m.SearchBmg}, {m.PlayingBmg}, {(m.FriendLaunch ? m.LaunchBmg : 0)}, 0x{m.FriendColorRGBA}u, " +
            $"{Quote(m.CountKey.Replace("{region}", m.Region.ToString()))}, {flags}, {flags2}, {m.ItemMask}, {m.CharacterMask}, " +
            $"{{{m.LightVehicles},{m.MediumVehicles},{m.HeavyVehicles}}}, {Convert.ToInt32(m.LowRoomPenalty)}, {m.RatingGap}, {m.RoomCeiling}, {m.GainFactor:0.0########}f}},");
    }
    Line("};");
    File.WriteAllText(args[2], output.ToString());
}
catch (Exception error)
{
    Console.Error.WriteLine("Worldwide configuration: " + error.Message);
    return 1;
}
return 0;
