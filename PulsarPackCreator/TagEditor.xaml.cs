using Pulsar_Pack_Creator.IO;
using System;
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
        public TagEditor(TagDefinition[] tags)
        {
            InitializeComponent();
            Rules.ItemsSource = TagDefinition.Rules;
            Characters.ItemsSource = TagDefinition.Characters;
            Badges.ItemsSource = TagDefinition.Badges;
            Tags = new(tags.Select(t => t with { }));
            Rows.ItemsSource = Tags;
        }

        void AddTag(object sender, RoutedEventArgs e)
        {
            if (Tags.Count >= 255) return;
            var tag = new TagDefinition();
            Tags.Add(tag);
            Rows.SelectedItem = tag;
            Rows.ScrollIntoView(tag);
        }

        void MoveTag(object sender, RoutedEventArgs e)
        {
            int index = Rows.SelectedIndex;
            int destination = index + (sender == MoveUp ? -1 : 1);
            if (index < 0 || destination < 0 || destination >= Tags.Count) return;
            Tags.Move(index, destination);
            Rows.SelectedIndex = destination;
            Rows.ScrollIntoView(Tags[destination]);
        }

        void RemoveTag(object sender, RoutedEventArgs e)
        {
            if (Rows.SelectedItem is TagDefinition tag) Tags.Remove(tag);
        }

        void ChooseColor(object sender, RoutedEventArgs e)
        {
            var tag = (TagDefinition)((Button)sender).DataContext;
            using var picker = new System.Windows.Forms.ColorDialog { FullOpen = true, Color = System.Drawing.ColorTranslator.FromHtml(tag.Color) };
            if (picker.ShowDialog() == System.Windows.Forms.DialogResult.OK) {
                tag.Color = $"#{picker.Color.R:X2}{picker.Color.G:X2}{picker.Color.B:X2}";
                Rows.Items.Refresh();
            }
        }

        void SaveTags(object sender, RoutedEventArgs e)
        {
            if (!Rows.CommitEdit(DataGridEditingUnit.Cell, true) || !Rows.CommitEdit(DataGridEditingUnit.Row, true)) return;
            try {
                TagDefinition.Encode(Tags.ToArray());
                DialogResult = true;
            } catch (InvalidDataException ex) {
                MessageBox.Show(this, ex.Message, "Online tags");
            }
        }
    }
}
