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
            var editor = new TagEditor(parameters.tags) { Owner = this };
            if (editor.ShowDialog() == true)
                parameters.tags = editor.Tags.ToArray();
        }
    }

    public record TagDefinition
    {
        public static readonly string[] Rules = { "Character races", "TT trophies", "VR", "Any custom races",
            "Custom slot races", "Character wins", "Total races", "Total wins", "Podiums", "BR", "CT trophies", "Ranking Badge" };
        public static readonly string[] Badges = { "Developer", "RWFC Moderator", "Major Contributor", "Contributor",
            "Supporter", "Translator", "Discord Staff", "Beta Tester" };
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

        // WPF tracks selected items by hash while their editable fields change.
        public override int GetHashCode() => Id.GetHashCode();

        const int RecordSize = 80;
        const uint Magic = 0x54414731;

        public static byte[] Encode(TagDefinition[] tags)
        {
            if (tags.Length == 0) return Array.Empty<byte>();
            if (tags.Length > 255 || tags.Select(t => t.Id).Distinct().Count() != tags.Length)
                throw new InvalidDataException("Use at most 255 distinct tags.");
            using var stream = new MemoryStream();
            using var writer = new BigEndianWriter(stream);
            writer.Write(Magic);
            writer.Write(tags.Length);
            foreach (var tag in tags) {
                int rule = Array.IndexOf(Rules, tag.Rule);
                int character = Array.IndexOf(Characters, tag.Character);
                uint required = tag.Threshold;
                if (tag.Rule == "Ranking Badge") {
                    int badge = Array.IndexOf(Badges, tag.Badge);
                    if (badge < 0) throw new InvalidDataException("Select a ranking badge.");
                    required = (uint)(10 + badge);
                }
                if (tag.Id == 0 || string.IsNullOrWhiteSpace(tag.Text) || tag.Text.Length > 32 ||
                    tag.Text.Any(c => char.IsControl(c) || char.IsSurrogate(c)) || required == 0 ||
                    rule < 0 || character < 0 || (rule == 4 && (character == 24 || tag.Slot is < 1 or > 100)))
                    throw new InvalidDataException("Use 1-32 printable characters and a positive requirement. Custom slots require a non-Mii character and slot 1-100.");
                writer.Write(tag.Id);
                writer.Write(required);
                writer.Write(Convert.ToUInt32(tag.Color.Substring(1), 16));
                writer.Write((byte)rule);
                writer.Write((byte)character);
                writer.Write(tag.Slot);
                writer.Write((byte)0);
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
            if (count < 0 || count > 255 || end - start != 8 + count * RecordSize)
                throw new InvalidDataException("Invalid tag count.");
            var tags = new TagDefinition[count];
            for (int i = 0; i < count; i++) {
                var tag = new TagDefinition {
                    Id = reader.ReadUInt32(), Threshold = reader.ReadUInt32(), Color = $"#{reader.ReadUInt32():X6}",
                    Rule = Rules[reader.ReadByte()], Character = Characters[reader.ReadByte()], Slot = reader.ReadByte()
                };
                reader.ReadByte();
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

        public TagEditor(TagDefinition[] tags)
        {
            InitializeComponent();
            const string messages = "temp/PulsarBMG.txt";
            foreach (string line in File.Exists(messages) ? File.ReadAllLines(messages) : PulsarRes.BMG.Split('\n')) {
                if (IOBase.TryParseBMGLine(line.TrimEnd(), out uint id, out string message) && id is >= 0x1183390 and <= 0x11833aa)
                    requirements[id] = message;
            }
            Rules.ItemsSource = TagDefinition.Rules;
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
            Count.Text = $"{Tags.Count} / 255";
            Details.Visibility = selected ? Visibility.Visible : Visibility.Collapsed;
            Empty.Visibility = selected ? Visibility.Collapsed : Visibility.Visible;
            Add.IsEnabled = Tags.Count < 255;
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
            CharacterField.Visibility = custom || tag.Rule is "Character races" or "Character wins" ? Visibility.Visible : Visibility.Collapsed;
            SlotField.Visibility = custom ? Visibility.Visible : Visibility.Collapsed;
            BadgeField.Visibility = badge ? Visibility.Visible : Visibility.Collapsed;
            AmountField.Visibility = badge ? Visibility.Collapsed : Visibility.Visible;
            AmountLabel.Text = tag.Rule switch {
                "VR" or "BR" => $"Required {tag.Rule}",
                "TT trophies" or "CT trophies" => "Trophies required",
                "Character wins" or "Total wins" => "Wins required",
                "Podiums" => "Podiums required",
                _ => "Races required"
            };
            Preview.Text = tag.Text;
            Hex.Text = tag.Color;
            Preview.Foreground = Swatch.Fill = (System.Windows.Media.Brush)new System.Windows.Media.BrushConverter().ConvertFromString(tag.Color);
            if (badge && tag.Badge == null)
                Description.Text = "Select a ranking badge.";
            else if (custom && (tag.Character == "Mii" || tag.Slot is < 1 or > 100))
                Description.Text = "Choose a non-Mii character and a slot from 1 to 100.";
            else if (!badge && tag.Threshold == 0)
                Description.Text = "Enter a positive whole number.";
            else {
                uint first = !badge && tag.Threshold == 1 ? 0x11833a0u : 0x1183390u;
                if (!requirements.TryGetValue(first + (uint)Rules.SelectedIndex, out string message))
                    message = tag.Rule switch {
                        "Ranking Badge" => $"Hold the {tag.Badge} badge.",
                        "Character races" or "Character wins" => $"{tag.Rule} ({tag.Character}): {tag.Threshold}",
                        "Custom slot races" => $"{tag.Character} (slot {tag.Slot}) races: {tag.Threshold}",
                        _ => $"{tag.Rule}: {tag.Threshold}"
                    };
                Description.Text = message
                    .Replace(@"\z{802,110000}", badge ? tag.Badge : tag.Character)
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
                TagDefinition.Encode(Tags.ToArray());
                DialogResult = true;
            } catch (InvalidDataException ex) {
                MessageBox.Show(this, ex.Message, "Online tags");
            }
        }
    }
}
