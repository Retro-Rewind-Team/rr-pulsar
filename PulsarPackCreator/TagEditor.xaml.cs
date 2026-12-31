using Pulsar_Pack_Creator.IO;
using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.IO;
using System.Linq;
using System.Text;
using System.Windows;
using System.Windows.Controls;

namespace Pulsar_Pack_Creator
{
    partial class MainWindow
    {
        void OnTagsClick(object sender, RoutedEventArgs e)
        {
            var tracks = cups.Take(ctsCupCount).SelectMany(cup => cup.tracks)
                .Select(t => string.IsNullOrWhiteSpace(t.commonName) ? t.main.trackName : t.commonName).ToArray();
            var editor = new TagEditor(parameters.tags, tracks) { Owner = this };
            if (editor.ShowDialog() == true)
                parameters.tags = editor.Tags.ToArray();
        }
    }

    public record TagDefinition
    {
        // Old race-only IDs decode to the same labels. Save using the later combined IDs.
        public static readonly string[] Rules = { "Character races or battles", "TT trophies", "VR", "Any custom races",
            "Custom slot races", "Character wins", "Total races", "Total wins", "Podiums", "BR", "CT trophies", "Ranking Badge",
            "Online track races", "Lose to player", "Beat staff ghost", "Vehicle races or battles", "Vehicle wins",
            "Friend code", "Online races", "Offline races", "Item hits delivered", "Item hits received",
            "Favorite character", "Set times on all tracks", "Beat all staff ghosts", "Beat a player",
            "Character races or battles", "Vehicle races or battles", "Set a time on a track", "Total battles",
            "Tricks", "Distance (km)", "Distance in first (km)", "Wii Wheel races or battles", "Favorite vehicle",
            "Online race opponents beaten", "Online race opponents lost to", "Online battle opponents beaten",
            "Online battle opponents lost to", "Grand Prix gold trophies", "Grand Prix star ranks", "Best VR leaderboard rank",
            "Item Rain races", "Online Time Trial races", "200cc races", "CT races", "Royale races" };
        public static readonly string[] Vehicles = {
            "Standard Kart S", "Standard Kart M", "Standard Kart L", "Booster Seat", "Classic Dragster", "Offroader",
            "Mini Beast", "Wild Wing", "Flame Flyer", "Cheep Charger", "Super Blooper", "Piranha Prowler",
            "Tiny Titan", "Daytripper", "Jetsetter", "Blue Falcon", "Sprinter", "Honeycoupe",
            "Standard Bike S", "Standard Bike M", "Standard Bike L", "Bullet Bike", "Mach Bike", "Flame Runner",
            "Bit Bike", "Sugarscoot", "Wario Bike", "Quacker", "Zip Zip", "Shooting Star",
            "Magikruiser", "Sneakster", "Spear", "Jet Bubble", "Dolphin Dasher", "Phantom"
        };
        public static readonly string[] Modes = { "Any mode", "150cc", "200cc", "150cc Feather", "200cc Feather" };
        public static readonly string[] Badges = { "Developer", "RWFC Moderator", "Major Contributor", "Contributor",
            "Supporter", "Translator", "Discord Staff", "Beta Tester",
            "Firestarter", "Leafstruck", "Summit Showdown", "Horizon", "Sunblossom", "Earthbound" };
        public static readonly string[] Characters = { "Mario", "Baby Peach", "Waluigi", "Bowser", "Baby Daisy",
            "Dry Bones", "Baby Mario", "Luigi", "Toad", "Donkey Kong", "Yoshi", "Wario", "Baby Luigi",
            "Toadette", "Koopa Troopa", "Daisy", "Peach", "Birdo", "Diddy Kong", "King Boo", "Bowser Jr.",
            "Dry Bowser", "Funky Kong", "Rosalina", "Mii" };

        public uint Id { get; init; } = (uint)Random.Shared.NextInt64(1, 1L << 32);
        public string Text { get; set; } = "";
        public string Color { get; set; } = "#FFFFFF";
        public string Rule { get; set; } = Rules[0];
        public string Character { get; set; } = Characters[0];
        public string Badge { get; set; }
        public byte Slot { get; set; } = 1;
        public uint Threshold { get; set; } = 1;

        public int Vehicle { get; set; } = -1;
        internal int RuleId => Array.LastIndexOf(Rules, Rule);
        public bool UsesVehicle => Rule is "Vehicle wins" or "Vehicle races or battles" or "Favorite vehicle";
        public int TrackIndex { get; set; } = -1;
        public int Mode { get; set; }
        public string FriendCode { get; set; } = "";
        public bool UsesTrack => Rule is "Online track races" or "Beat staff ghost" or "Set a time on a track";
        public bool UsesFriendCode => Rule is "Lose to player" or "Beat a player" or "Friend code";
        public bool UsesAmount => !UsesFriendCode && Rule is not ("Ranking Badge" or "Beat staff ghost" or "Set a time on a track"
            or "Set times on all tracks" or "Beat all staff ghosts" or "Favorite vehicle" or "Favorite character");

        public bool TryGetFriendCode(out ulong code)
        {
            code = 0;
            if (!System.Text.RegularExpressions.Regex.IsMatch(FriendCode, @"^([0-9]{12}|[0-9]{4}-[0-9]{4}-[0-9]{4})$"))
                return false;
            code = ulong.Parse(FriendCode.Replace("-", ""));
            uint pid = (uint)code;
            byte[] data = { (byte)pid, (byte)(pid >> 8), (byte)(pid >> 16), (byte)(pid >> 24), (byte)'J', (byte)'C', (byte)'M', (byte)'R' };
            return pid != 0 && code >> 32 == (uint)(System.Security.Cryptography.MD5.HashData(data)[0] >> 1);
        }

        // WPF tracks selected items by hash while their editable fields change.
        public override int GetHashCode() => Id.GetHashCode();

        public const int Capacity = 511;
        const int RecordSize = 80;
        const uint Magic = 0x54414731;

        public static byte[] Encode(TagDefinition[] tags, int trackCount = 65536)
        {
            if (tags.Length == 0) return Array.Empty<byte>();
            if (tags.Length > Capacity || tags.Select(t => t.Id).Distinct().Count() != tags.Length)
                throw new InvalidDataException($"Use at most {Capacity} distinct tags.");
            using var stream = new MemoryStream();
            using var writer = new BigEndianWriter(stream);
            writer.Write(Magic);
            writer.Write(tags.Length);
            foreach (var tag in tags) {
                int rule = tag.RuleId;
                int character = Array.IndexOf(Characters, tag.Character);
                uint required = tag.UsesAmount ? tag.Threshold : 1;
                byte slot = tag.Slot;
                byte mode = 0;
                if (tag.UsesTrack) {
                    if (tag.TrackIndex < 0 || tag.TrackIndex >= trackCount || tag.TrackIndex > ushort.MaxValue)
                        throw new InvalidDataException($"Select a track for {tag.Text}.");
                    character = tag.TrackIndex >> 8;
                    slot = (byte)tag.TrackIndex;
                    if (tag.Rule == "Beat staff ghost") {
                        if (tag.Mode < 0 || tag.Mode >= Modes.Length)
                            throw new InvalidDataException("Select a Time Trial mode.");
                        mode = (byte)tag.Mode;
                        required = 1;
                    }
                } else if (tag.UsesFriendCode) {
                    if (!tag.TryGetFriendCode(out ulong code))
                        throw new InvalidDataException($"Enter a valid Mario Kart Wii friend code for {tag.Text}.");
                    required = (uint)code;
                    character = (int)(code >> 32);
                    slot = 0;
                } else if (tag.UsesVehicle) {
                    if (tag.Vehicle < 0 || tag.Vehicle >= Vehicles.Length)
                        throw new InvalidDataException($"Select a vehicle for {tag.Text}.");
                    character = tag.Vehicle;
                    slot = 0;
                } else if (tag.Rule == "Ranking Badge") {
                    int badge = Array.IndexOf(Badges, tag.Badge);
                    if (badge < 0) throw new InvalidDataException("Select a ranking badge.");
                    required = (uint)(10 + badge);
                }
                if (tag.Id == 0 || string.IsNullOrWhiteSpace(tag.Text) || tag.Text.Length > 32 ||
                    tag.Text.Any(c => char.IsControl(c) || char.IsSurrogate(c)) || required == 0 ||
                    rule < 0 || (tag.Rule == "Best VR leaderboard rank" && required > 500) || character < 0 || (rule == 4 && (character == 24 || tag.Slot is < 1 or > 100)))
                    throw new InvalidDataException("Use 1-32 printable characters and a positive requirement. Custom slots require a non-Mii character and slot 1-100.");
                writer.Write(tag.Id);
                writer.Write(required);
                writer.Write(Convert.ToUInt32(tag.Color.Substring(1), 16));
                writer.Write((byte)rule);
                writer.Write((byte)character);
                writer.Write(slot);
                writer.Write(mode);
                writer.Write(Encoding.BigEndianUnicode.GetBytes(tag.Text.PadRight(32, (char)0)));
            }
            return stream.ToArray();
        }

        public static TagDefinition[] Decode(byte[] data, int start, int end)
        {
            if (start == end) return Array.Empty<TagDefinition>();
            start = (start + 3) & ~3;
            using var reader = new BigEndianReader(new MemoryStream(data, start, end - start));
            if (reader.ReadUInt32() != Magic) throw new InvalidDataException("Invalid tag section.");
            int count = reader.ReadInt32();
            if (count < 0 || count > Capacity || end - start != 8 + count * RecordSize)
                throw new InvalidDataException("Invalid tag count.");
            var tags = new TagDefinition[count];
            for (int i = 0; i < count; i++) {
                var tag = new TagDefinition {
                    Id = reader.ReadUInt32(), Threshold = reader.ReadUInt32(), Color = $"#{reader.ReadUInt32():X6}",
                };
                int rule = reader.ReadByte();
                int character = reader.ReadByte();
                byte slot = reader.ReadByte();
                byte mode = reader.ReadByte();
                if (rule >= Rules.Length) throw new InvalidDataException("Unknown tag rule.");
                tag.Rule = Rules[rule];
                if (tag.UsesTrack) {
                    tag.TrackIndex = (character << 8) | slot;
                    tag.Mode = mode;
                } else if (tag.UsesFriendCode) {
                    ulong code = ((ulong)character << 32) | tag.Threshold;
                    tag.FriendCode = $"{code:0000-0000-0000}";
                    tag.Threshold = 1;
                } else if (tag.UsesVehicle) {
                    tag.Vehicle = character;
                } else {
                    if (character >= Characters.Length) throw new InvalidDataException("Invalid tag character.");
                    tag.Character = Characters[character];
                    tag.Slot = slot;
                }
                if (tag.Rule == "Ranking Badge") {
                    if (tag.Threshold < 10 || tag.Threshold >= 10 + Badges.Length)
                        throw new InvalidDataException("Invalid ranking badge.");
                    tag.Badge = Badges[tag.Threshold - 10];
                }
                tag.Text = Encoding.BigEndianUnicode.GetString(reader.ReadBytes(64)).TrimEnd((char)0);
                tags[i] = tag;
            }
            Encode(tags);
            return tags;
        }
    }

    public partial class TagEditor : Window
    {
        public ObservableCollection<TagDefinition> Tags { get; }
        readonly Dictionary<uint, string> requirements = new();
        bool loading;

        readonly string[] trackNames;

        public TagEditor(TagDefinition[] tags, string[] tracks = null)
        {
            InitializeComponent();
            trackNames = tracks ?? Array.Empty<string>();
            Tracks.ItemsSource = trackNames.Select((name, i) => $"{name}  (Cup {i / 4 + 1}, {i % 4 + 1})").ToArray();
            Modes.ItemsSource = TagDefinition.Modes;
            Vehicles.ItemsSource = TagDefinition.Vehicles;
            const string messages = "temp/PulsarBMG.txt";
            foreach (string line in PulsarRes.BMG.Split('\n').Concat(File.Exists(messages) ? File.ReadLines(messages) : Array.Empty<string>())) {
                if (IOBase.TryParseBMGLine(line.TrimEnd(), out uint id, out string message) && id is >= 0x1183390 and <= 0x118341a)
                    requirements[id] = message;
            }
            Rules.ItemsSource = TagDefinition.Rules.Distinct().ToArray();
            Characters.ItemsSource = TagDefinition.Characters;
            Badges.ItemsSource = TagDefinition.Badges;
            Tags = new(tags.Select(t => t with { }));
            Rows.ItemsSource = Tags;
            Rows.SelectedIndex = 0;
            UpdateButtons();
        }

        void UpdateButtons()
        {
            int index = Rows.SelectedIndex;
            bool selected = index >= 0;
            Count.Text = $"{Tags.Count} / {TagDefinition.Capacity}";
            Details.Visibility = selected ? Visibility.Visible : Visibility.Collapsed;
            Empty.Visibility = selected ? Visibility.Collapsed : Visibility.Visible;
            Add.IsEnabled = Tags.Count < TagDefinition.Capacity;
            Duplicate.IsEnabled = selected && Add.IsEnabled;
            Remove.IsEnabled = selected;
            MoveUp.IsEnabled = Search.Text.Length == 0 && index > 0;
            MoveDown.IsEnabled = Search.Text.Length == 0 && selected && index + 1 < Tags.Count;
        }

        void FilterTags(object sender, TextChangedEventArgs e) => FilterTags();

        void FilterTags()
        {
            string query = Search.Text.Trim();
            Rows.ItemsSource = query.Length == 0 ? Tags : Tags.Where(t =>
                t.Text.Contains(query, StringComparison.OrdinalIgnoreCase) ||
                t.Rule.Contains(query, StringComparison.OrdinalIgnoreCase)).ToArray();
            Rows.SelectedIndex = 0;
            UpdateButtons();
        }

        void SelectTag(object sender, SelectionChangedEventArgs e)
        {
            if (loading) return;
            UpdateButtons();
            if (Rows.SelectedItem is not TagDefinition tag) return;
            loading = true;
            TagName.Text = tag.Text;
            Rules.SelectedItem = tag.Rule;
            Characters.SelectedItem = tag.Character;
            Badges.SelectedItem = tag.Badge;
            Tracks.SelectedIndex = tag.TrackIndex < trackNames.Length ? tag.TrackIndex : -1;
            Modes.SelectedIndex = tag.Mode;
            Vehicles.SelectedIndex = tag.Vehicle;
            FriendCode.Text = tag.FriendCode;
            Amount.Text = tag.Threshold.ToString();
            Slot.Text = tag.Slot.ToString();
            loading = false;
            ShowPreview(tag);
        }

        void UpdateTag(object sender, RoutedEventArgs e)
        {
            if (loading || Rows.SelectedItem is not TagDefinition tag) return;
            tag.Text = TagName.Text;
            tag.Rule = (string)Rules.SelectedItem;
            tag.Character = (string)Characters.SelectedItem;
            tag.Badge = (string)Badges.SelectedItem;
            tag.TrackIndex = Tracks.SelectedIndex;
            tag.Mode = Modes.SelectedIndex;
            tag.Vehicle = Vehicles.SelectedIndex;
            tag.FriendCode = FriendCode.Text;
            tag.Threshold = uint.TryParse(Amount.Text, out uint amount) ? amount : 0;
            tag.Slot = byte.TryParse(Slot.Text, out byte slot) ? slot : (byte)0;
            ShowPreview(tag);
            if (sender == TagName || sender == Rules) RefreshList();
        }

        void RefreshList()
        {
            loading = true;
            Rows.Items.Refresh();
            loading = false;
        }

        void ShowPreview(TagDefinition tag)
        {
            bool badge = tag.Rule == "Ranking Badge";
            bool custom = tag.Rule == "Custom slot races";
            CharacterField.Visibility = custom || tag.Rule is "Character wins" or "Favorite character" or "Character races or battles" ? Visibility.Visible : Visibility.Collapsed;
            SlotField.Visibility = custom ? Visibility.Visible : Visibility.Collapsed;
            BadgeField.Visibility = badge ? Visibility.Visible : Visibility.Collapsed;
            bool ghost = tag.Rule == "Beat staff ghost";
            VehicleField.Visibility = tag.UsesVehicle ? Visibility.Visible : Visibility.Collapsed;
            TrackField.Visibility = tag.UsesTrack ? Visibility.Visible : Visibility.Collapsed;
            ModeField.Visibility = ghost ? Visibility.Visible : Visibility.Collapsed;
            FriendField.Visibility = tag.UsesFriendCode ? Visibility.Visible : Visibility.Collapsed;
            AmountField.Visibility = tag.UsesAmount ? Visibility.Visible : Visibility.Collapsed;
            AmountLabel.Text = tag.Rule switch {
                "Best VR leaderboard rank" => "Top placement (1-500)",
                "VR" or "BR" => $"Required {tag.Rule}",
                "TT trophies" or "CT trophies" => "Trophies required",
                "Character wins" or "Total wins" or "Vehicle wins" => "Wins required",
                "Podiums" => "Podiums required",
                "Distance (km)" or "Distance in first (km)" => "Kilometers required",
                _ => "Required count"
            };
            Preview.Text = tag.Text;
            Hex.Text = tag.Color;
            Preview.Foreground = Swatch.Fill = (System.Windows.Media.Brush)new System.Windows.Media.BrushConverter().ConvertFromString(tag.Color);
            if (badge && tag.Badge == null)
                Description.Text = "Select a ranking badge.";
            else if (custom && (tag.Character == "Mii" || tag.Slot is < 1 or > 100))
                Description.Text = "Choose a non-Mii character and a slot from 1 to 100.";
            else if (tag.UsesVehicle && tag.Vehicle < 0)
                Description.Text = "Select a vehicle.";
            else if (tag.UsesTrack && Tracks.SelectedIndex < 0)
                Description.Text = "Select a track.";
            else if (tag.UsesFriendCode && !tag.TryGetFriendCode(out _))
                Description.Text = "Enter a valid Mario Kart Wii friend code.";
            else if (tag.UsesAmount && tag.Threshold == 0)
                Description.Text = "Enter a positive whole number.";
            else if (tag.Rule is "Item Rain races" or "Online Time Trial races" or "200cc races" or "CT races" or "Royale races")
                Description.Text = $"Play {tag.Threshold} {tag.Rule}.";
            else {
                uint first = !badge && !tag.UsesFriendCode && tag.Threshold == 1 ? 0x11833a0u : 0x1183390u;
                uint id = ghost ? 0x11833c0u + (uint)tag.Mode : first + (uint)tag.RuleId;
                int stat = tag.RuleId - Array.IndexOf(TagDefinition.Rules, "Friend code");
                if (tag.Rule == "Best VR leaderboard rank")
                    id = 0x118341au;
                else if (stat >= 0)
                    id = 0x1183400u + (uint)stat;
                else if (tag.Rule == "Vehicle wins")
                    id = tag.Threshold == 1 ? 0x11833c8u : 0x11833c6u;
                string target = tag.UsesTrack ? trackNames[tag.TrackIndex] : tag.UsesVehicle ? TagDefinition.Vehicles[tag.Vehicle]
                    : badge ? tag.Badge : tag.Character;
                if (!requirements.TryGetValue(id, out string message))
                    message = tag.Rule switch {
                        "Ranking Badge" => $"Hold the {tag.Badge} badge.",
                        "Friend code" => $"Use friend code {tag.FriendCode}.",
                        "Beat a player" => $"Finish ahead of {tag.FriendCode} online.",
                        "Lose to player" => $"Finish behind {tag.FriendCode} online.",
                        "Set times on all tracks" => "Set a time on every track in this pack.",
                        "Beat all staff ghosts" => "Beat a staff ghost on every track in this pack.",
                        "Set a time on a track" => $"Set a time on {target}.",
                        "Beat staff ghost" => $"Beat a staff ghost on {target} ({TagDefinition.Modes[tag.Mode]}).",
                        "Favorite character" or "Favorite vehicle" => $"{tag.Rule}: {target}",
                        "Character wins" or "Character races or battles" => $"{tag.Rule} ({target}): {tag.Threshold}",
                        _ when tag.UsesVehicle || tag.UsesTrack => $"{tag.Rule} ({target}): {tag.Threshold}",
                        "Custom slot races" => $"{tag.Character} (slot {tag.Slot}) races: {tag.Threshold}",
                        _ => $"{tag.Rule}: {tag.Threshold}"
                    };
                if (tag.Rule is "Set times on all tracks" or "Beat all staff ghosts")
                    message = message.Replace("retro track", "track in this pack");
                Description.Text = message
                    .Replace(@"\z{802,110000}", target)
                    .Replace(@"\z{a02,2000000000}", tag.FriendCode)
                    .Replace(@"\z{a02,1000000000}", tag.Threshold.ToString())
                    .Replace(@"\z{a02,1000010000}", tag.Slot.ToString());
            }
        }

        void AddTag(object sender, RoutedEventArgs e)
        {
            var tag = new TagDefinition();
            if (sender == Duplicate && Rows.SelectedItem is TagDefinition original)
                tag = original with { Id = tag.Id };
            Search.Clear();
            Tags.Add(tag);
            Rows.SelectedItem = tag;
            Rows.ScrollIntoView(tag);
            TagName.Focus();
            TagName.SelectAll();
        }

        void MoveTag(object sender, RoutedEventArgs e)
        {
            int index = Rows.SelectedIndex;
            int destination = index + (sender == MoveUp ? -1 : 1);
            Tags.Move(index, destination);
            Rows.SelectedIndex = destination;
            Rows.ScrollIntoView(Tags[destination]);
            UpdateButtons();
        }

        void RemoveTag(object sender, RoutedEventArgs e)
        {
            if (Rows.SelectedItem is not TagDefinition tag) return;
            if (MessageBox.Show(this, $"Remove \"{tag.Text}\"? Recreating it will give it a new unlock ID.",
                "Online tags", MessageBoxButton.YesNo, MessageBoxImage.Warning, MessageBoxResult.No) != MessageBoxResult.Yes) return;
            int index = Rows.SelectedIndex;
            Tags.Remove(tag);
            FilterTags();
            Rows.SelectedIndex = Math.Min(index, Rows.Items.Count - 1);
            UpdateButtons();
        }

        void ChooseColor(object sender, RoutedEventArgs e)
        {
            var tag = (TagDefinition)Rows.SelectedItem;
            using var picker = new System.Windows.Forms.ColorDialog { FullOpen = true, Color = System.Drawing.ColorTranslator.FromHtml(tag.Color) };
            if (picker.ShowDialog() == System.Windows.Forms.DialogResult.OK) {
                tag.Color = $"#{picker.Color.R:X2}{picker.Color.G:X2}{picker.Color.B:X2}";
                ShowPreview(tag);
                RefreshList();
            }
        }

        void SaveTags(object sender, RoutedEventArgs e)
        {
            try {
                TagDefinition.Encode(Tags.ToArray(), trackNames.Length);
                DialogResult = true;
            } catch (InvalidDataException ex) {
                MessageBox.Show(this, ex.Message, "Online tags");
            }
        }
    }
}
