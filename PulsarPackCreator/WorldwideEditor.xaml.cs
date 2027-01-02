using Microsoft.Win32;
using System;
using System.Linq;
using System.Text.Json;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;

namespace Pulsar_Pack_Creator;

partial class MainWindow
{
    void OnWorldwideClick(object sender, RoutedEventArgs e) => new WorldwideEditor { Owner = this }.ShowDialog();
}

public partial class WorldwideEditor : Window
{
    WorldwideConfig config = new();
    string path;
    bool dirty;
    object selected;
    string currentSection;
    WorldwideGroup Group => Groups.SelectedItem as WorldwideGroup;

    public WorldwideEditor()
    {
        InitializeComponent();
        Closing += (_, e) => e.Cancel = !CanDiscard();
        LoadConfig();
    }

    bool CanDiscard() => !dirty || MessageBox.Show(this, "Discard unsaved changes?", Title,
        MessageBoxButton.YesNo, MessageBoxImage.Warning) == MessageBoxResult.Yes;

    void Changed()
    {
        dirty = true;
        FileName.Text = (path ?? "New configuration") + "  *";
    }

    void LoadConfig()
    {
        AddGroupButton.IsEnabled = !config.Competitive;
        Modes.ItemsSource = null;
        Groups.ItemsSource = config.Groups;
        Groups.SelectedIndex = 0;
        if (Group == null) ShowSettings(null, null);
        else Modes.SelectedIndex = 0;
        dirty = false;
        FileName.Text = path ?? "Open WWConfig.pul or CompConfig.pul.";
    }

    void OpenConfig(object sender, RoutedEventArgs e)
    {
        if (!CanDiscard()) return;
        var dialog = new OpenFileDialog { Filter = "Worldwide modes|WWConfig.pul;CompConfig.pul|Configuration files|*.pul" };
        if (dialog.ShowDialog(this) != true) return;
        try
        {
            config = WorldwideConfig.Open(dialog.FileName);
            path = dialog.FileName;
            LoadConfig();
        }
        catch (Exception ex) { MessageBox.Show(this, ex.Message, "Cannot open worldwide configuration"); }
    }

    void Save(object sender, RoutedEventArgs e) => SaveConfig(path);
    void SaveAs(object sender, RoutedEventArgs e) => SaveConfig(null);

    void SaveConfig(string target)
    {
        try
        {
            config.Validate();
            if (target == null)
            {
                var dialog = new SaveFileDialog { Filter = "Worldwide configuration|*.pul", FileName = config.Competitive ? "CompConfig.pul" : "WWConfig.pul" };
                if (dialog.ShowDialog(this) != true) return;
                target = dialog.FileName;
            }
            config.Save(target);
            path = target;
            FileName.Text = target;
            dirty = false;
        }
        catch (Exception ex) { MessageBox.Show(this, ex.Message, "Cannot save worldwide configuration"); }
    }

    void SelectGroup(object sender, SelectionChangedEventArgs e)
    {
        Modes.ItemsSource = config.Modes.Where(m => m.Group == Group?.Name).ToList();
        if (Group != null) EditGroup(null, null);
    }

    void SelectMode(object sender, SelectionChangedEventArgs e)
    {
        if (Modes.SelectedItem is WorldwideMode mode) Show(mode, "General");
    }

    void ShowSettings(object sender, RoutedEventArgs e)
    {
        Modes.SelectedIndex = -1;
        Show(config, "Worldwide settings");
    }

    void EditGroup(object sender, RoutedEventArgs e)
    {
        if (Group == null) return;
        Modes.SelectedIndex = -1;
        Show(Group, "Menu group");
    }

    void AddGroup(object sender, RoutedEventArgs e)
    {
        int number = config.Groups.Count + 1;
        while (config.Groups.Any(g => g.Name == $"Group {number}")) number++;
        var group = new WorldwideGroup { Name = $"Group {number}", Slots = Group?.Slots };
        config.Groups.Add(group);
        Groups.Items.Refresh();
        Groups.SelectedItem = group;
        Changed();
    }

    void AddMode(object sender, RoutedEventArgs e)
    {
        if (Group == null) AddGroup(null, null);
        var mode = new WorldwideMode { Name = "New mode", DefaultLogin = config.Modes.Count == 0,
            LightVehicles = 4095, MediumVehicles = 4095, HeavyVehicles = 4095, CharacterMask = 0x7ffffff,
            ItemMask = 0x7ffff, RoyaleBalloons = 1 };
        InsertMode(mode);
    }

    void InsertMode(WorldwideMode mode)
    {
        if (config.Competitive)
        {
            if (config.Modes.Count >= 3)
            {
                MessageBox.Show(this, "All three server-backed CR IDs are in use.");
                return;
            }
            mode.Rating = Enum.GetValues<RatingType>().First(r => r >= RatingType.RetroCR && config.Modes.All(m => m.Rating != r));
        }
        int region = 0;
        while (config.Modes.Any(m => m.Region == region)) region++;
        if (region >= 255) { MessageBox.Show(this, "All regions are in use."); return; }
        mode.Region = (byte)region;
        mode.Group = Group.Name;
        config.Modes.Add(mode);
        SelectGroup(null, null);
        Modes.SelectedItem = mode;
        Modes.ScrollIntoView(mode);
        Changed();
    }

    void Duplicate(object sender, RoutedEventArgs e)
    {
        if (selected is WorldwideMode mode)
        {
            var copy = JsonSerializer.Deserialize<WorldwideMode>(JsonSerializer.Serialize(mode));
            copy.DefaultLogin = false;
            copy.BonusOrder = 0;
            copy.Name += " copy";
            InsertMode(copy);
        }
        else if (selected is WorldwideGroup group && !config.Competitive)
        {
            AddGroup(null, null);
            Group.LabelBmg = group.LabelBmg;
            EditGroup(null, null);
        }
    }

    void Remove(object sender, RoutedEventArgs e)
    {
        if (selected is WorldwideMode mode)
        {
            config.Modes.Remove(mode);
            SelectGroup(null, null);
        }
        else if (selected is WorldwideGroup group)
        {
            if (config.Competitive) return;
            if (Modes.Items.Count > 0) { MessageBox.Show(this, "Move or remove the modes in this group first."); return; }
            config.Groups.Remove(group);
            Groups.Items.Refresh();
            Groups.SelectedIndex = 0;
            if (Group == null) ShowSettings(null, null);
        }
        else return;
        Changed();
    }

    void MoveUp(object sender, RoutedEventArgs e) => MoveEntry(-1);
    void MoveDown(object sender, RoutedEventArgs e) => MoveEntry(1);

    void MoveEntry(int delta)
    {
        var item = selected;
        var rows = item is WorldwideGroup ? Groups : Modes;
        int target = rows.SelectedIndex + delta;
        if (item == config || target < 0 || target >= rows.Items.Count) return;
        System.Collections.IList list = item is WorldwideGroup ? config.Groups : config.Modes;
        int a = list.IndexOf(item), b = list.IndexOf(rows.Items[target]);
        (list[a], list[b]) = (list[b], list[a]);
        if (rows == Groups) Groups.Items.Refresh();
        else SelectGroup(null, null);
        rows.SelectedItem = item;
        rows.ScrollIntoView(item);
        Changed();
    }

    void Show(object entry, string section)
    {
        selected = entry;
        currentSection = section;
        Fields.Children.Clear();
        Sections.Children.Clear();
        Scroll.ScrollToTop();
        Hint.Text = "";
        HeadingText.Text = entry is WorldwideMode m ? m.Name : section;
        if (entry is WorldwideMode mode)
        {
            foreach (string name in new[] { "General", "Rules", "Vehicles", "Characters", "Items", "Rating", "Messages" })
            {
                var button = new Button { Content = name, Margin = new Thickness(0, 0, 4, 4),
                    FontWeight = name == section ? FontWeights.Bold : FontWeights.Normal };
                button.Click += (_, _) => Show(mode, name);
                Sections.Children.Add(button);
            }
        }
        switch (section)
        {
            case "Worldwide settings":
                if (config.Competitive)
                {
                    Field("CRLabelBmg", "CR label BMG ID");
                    Field("CountUrl", "Player count URL");
                    Hint.Text = "Competitive VS opens its mode buttons directly. Edit the group to change its label and button layouts.";
                    break;
                }
                Field("GroupSlots", "Group button layouts");
                Field("VRLabelBmg", "VR label BMG ID");
                Field("BRLabelBmg", "BR label BMG ID");
                Field("CountUrl", "Player count URL");
                Header("Rating bonus schedule");
                Field("BonusFactor", "Multiplier");
                Field("PeriodWeeks", "Repeat every (weeks)");
                Field("WeekOffset", "First week in cycle");
                Checklist("Active days", new[] { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" },
                    config.BonusDays, bits => config.BonusDays = (byte)bits);
                Hint.Text = "Week 0 starts January 1, 2024. Set each mode's rotation position under Rating. Group layouts use layout:variant pairs separated by commas.";
                break;
            case "Menu group":
                Field("Name", "Group name");
                Field("LabelBmg", "Group label BMG ID");
                Field("Slots", "Mode button layouts");
                Hint.Text = "Use one to three layout:variant pairs separated by commas. Base uses the original VS button. Additional modes appear on the next page.";
                break;
            case "General":
                Field("Name", "Mode name");
                Field("Group", "Menu group");
                Field("Region", "Matchmaking region");
                Field("Tracks", "Track pool");
                Field("Rating", "Rating to display and award");
                Field("CountKey", "Player count key");
                Field("DefaultLogin", config.Competitive ? "Select by default in competitive VS" : "Use as the default when connecting");
                if (!config.Competitive) Field("FriendLaunch", "Allow hosts to start this mode from a friend room");
                Hint.Text = "Choose a unique region from 0 to 254. Use {region} in the player count key to follow region changes. In-game text comes from Messages.";
                break;
            case "Rules":
                Field("Chance100", "100cc chance (%)");
                Field("Chance150", "150cc chance (%)");
                Field("ChanceMirror", "Mirror chance (%)");
                Field("Transmission", "Transmission");
                Field("Knockout", "Knockout");
                Field("RoyaleBalloons", "Battle Royale balloons");
                Field("LapMultiplier", "Battle Royale laps");
                foreach (var pair in new[] { ("Force200","Force 200cc"), ("OnlineTT","Online time trial"), ("Feather","Feather"),
                    ("ChangeCombo","Allow combo changes"), ("FinalRound","Always play a KO final"), ("Vanilla","Vanilla restrictions"),
                    ("FreeForAll","Free-for-all battle"), ("Elimination","Battle elimination"), ("NoBrakeDrift","Disable brake drift"),
                    ("NoUMTs","Disable ultra mini-turbos"), ("NoHybridDrift","Disable hybrid drift") }) Field(pair.Item1, pair.Item2);
                Hint.Text = "Engine chances must total 100%. Force 200cc overrides the draw.";
                break;
            case "Vehicles":
                var vehicles = (WorldwideMode)entry;
                for (int weight = 0; weight < 3; weight++)
                {
                    int index = weight;
                    var names = TagDefinition.Vehicles.Where((_, i) => i % 3 == index).ToArray();
                    var masks = new[] { vehicles.LightVehicles, vehicles.MediumVehicles, vehicles.HeavyVehicles };
                    Checklist(new[] { "Light", "Medium", "Heavy" }[index], names, masks[index], bits =>
                    {
                        if (index == 0) vehicles.LightVehicles = (ushort)bits;
                        if (index == 1) vehicles.MediumVehicles = (ushort)bits;
                        if (index == 2) vehicles.HeavyVehicles = (ushort)bits;
                    });
                }
                Hint.Text = "Checked vehicles are available. Keep at least one vehicle in each weight class.";
                break;
            case "Characters":
                int[] slots = { 6, 12, 8, 13, 1, 14, 4, 5, 0, 7, 10, 17, 16, 18, 15, 20, 11, 2, 19, 23, 9, 22, 3, 21 };
                var characters = slots.Select(i => TagDefinition.Characters[i]).Concat(new[] { "Mii Outfit A", "Mii Outfit B", "Mii Outfit C" });
                Checklist("Allowed characters", characters.ToArray(), ((WorldwideMode)entry).CharacterMask, bits => ((WorldwideMode)entry).CharacterMask = bits);
                break;
            case "Items":
                Field("Items", "Item rules");
                Field("NormalThunderCloud", "Use the normal Thunder Cloud");
                Field("AllItemsCanLand", "Allow all items to land");
                Field("FastRespawn", "Faster item box respawn");
                Checklist("Allowed items", new[] { "Green Shell", "Red Shell", "Banana", "Fake Item Box", "Mushroom", "Triple Mushrooms",
                    "Bob-omb", "Blue Shell", "Lightning", "Star", "Golden Mushroom", "Mega Mushroom", "Blooper", "POW Block",
                    "Thunder Cloud", "Bullet Bill", "Triple Green Shells", "Triple Red Shells", "Triple Bananas" },
                    ((WorldwideMode)entry).ItemMask, bits => ((WorldwideMode)entry).ItemMask = bits);
                Hint.Text = "Select None under Item rules to disable items entirely.";
                break;
            case "Rating":
                Field("Rating", "Rating to display and award");
                if (config.Competitive)
                {
                    Hint.Text = "Each CR ID maps to a saved and server-backed rating. Keep the ID when renaming or moving a mode.";
                    break;
                }
                Field("BonusOrder", "Bonus rotation position");
                if (((WorldwideMode)entry).Rating == RatingType.BR)
                {
                    Hint.Text = "Set the rotation position to 0 to skip bonuses. Low-room penalties apply only to VR.";
                    break;
                }
                Field("LowRoomPenalty", "Reduce VR gains in lower-rated rooms");
                Field("RatingGap", "Minimum rating gap");
                Field("RoomCeiling", "Maximum opponent average");
                Field("GainFactor", "Fraction of gain retained");
                Hint.Text = "Set the rotation position to 0 to skip bonuses. A gain fraction of 0.15 keeps 15% of the normal gain.";
                break;
            case "Messages":
                Field("LabelBmg", "Mode name BMG ID");
                Field("DescriptionBmg", "Description BMG ID");
                Field("SearchBmg", "Search title BMG ID");
                Field("PlayingBmg", "Friend status BMG ID");
                if (!config.Competitive) Field("LaunchBmg", "Friend room start BMG ID");
                Field("FriendColorRGBA", "Friend color (RGBA)");
                Hint.Text = "Enter BMG IDs in decimal or with a 0x prefix. Zero keeps the game's search title or friend status. Use eight hex digits for RGBA.";
                break;
        }
    }

    void Header(string title) => Fields.Children.Add(new TextBlock { Text = title, Style = (Style)FindResource("Heading"), Margin = new Thickness(0, 14, 0, 6) });

    void Checklist(string title, string[] names, uint mask, Action<uint> save)
    {
        var bar = new DockPanel { Margin = new Thickness(0, 10, 0, 6) };
        var grid = new UniformGrid { Columns = 3 };
        var count = new TextBlock { Style = (Style)FindResource("Heading"), VerticalAlignment = VerticalAlignment.Center };
        void Update()
        {
            uint bits = 0;
            int total = 0;
            for (int i = 0; i < names.Length; i++)
                if (((CheckBox)grid.Children[i]).IsChecked == true) { bits |= 1u << i; total++; }
            count.Text = $"{title}  ({total}/{names.Length})";
            save(bits);
        }
        foreach (bool enabled in new[] { false, true })
        {
            var button = new Button { Content = enabled ? "Select all" : "Clear", Margin = new Thickness(5, 0, 0, 0) };
            DockPanel.SetDock(button, Dock.Right);
            bar.Children.Add(button);
            button.Click += (_, _) =>
            {
                foreach (CheckBox box in grid.Children) box.IsChecked = enabled;
                Update();
                Changed();
            };
        }
        bar.Children.Add(count);
        for (int i = 0; i < names.Length; i++)
        {
            var box = new CheckBox { Content = names[i], IsChecked = (mask & (1u << i)) != 0 };
            box.Click += (_, _) => { Update(); Changed(); };
            grid.Children.Add(box);
        }
        Update();
        Fields.Children.Add(bar);
        Fields.Children.Add(grid);
    }

    void Field(string key, string label)
    {
        if (config.Competitive && key is ("Knockout" or "RoyaleBalloons" or "LapMultiplier" or "FinalRound" or "FreeForAll" or "Elimination")) return;
        var entry = selected;
        var property = entry.GetType().GetProperty(key);
        var type = property.PropertyType;
        object value = property.GetValue(entry);
        var row = new DockPanel { Margin = new Thickness(0, 0, 0, 8) };
        Fields.Children.Add(row);
        if (type == typeof(bool))
        {
            var check = new CheckBox { Content = label, IsChecked = (bool)value };
            check.Click += (_, _) =>
            {
                if (key == "DefaultLogin" && check.IsChecked == true)
                    foreach (var mode in config.Modes) mode.DefaultLogin = false;
                property.SetValue(entry, check.IsChecked == true);
                Changed();
            };
            row.Children.Add(check);
            return;
        }
        row.Children.Add(new TextBlock { Text = label, Width = 210, VerticalAlignment = VerticalAlignment.Center });
        if (type.IsEnum || key == "Group")
        {
            System.Collections.IEnumerable values = type.IsEnum ? Enum.GetValues(type) : config.Groups.Select(g => g.Name);
            if (key == "Rating")
                values = Enum.GetValues<RatingType>().Where(r => (r >= RatingType.RetroCR) == config.Competitive);
            if (key == "Tracks" && config.Competitive)
                values = Enum.GetValues<TrackPool>().Where(t => t != TrackPool.Battle);
            var box = new ComboBox { ItemsSource = values, SelectedItem = value };
            box.SelectionChanged += (_, _) =>
            {
                if (box.SelectedItem == null) return;
                property.SetValue(entry, box.SelectedItem);
                Changed();
                if (key == "Group")
                {
                    Groups.SelectedItem = config.Groups.First(g => g.Name == (string)box.SelectedItem);
                    Modes.SelectedItem = entry;
                }
                else if (key == "Rating")
                {
                    var mode = (WorldwideMode)entry;
                    if (mode.Rating == RatingType.BR) mode.LowRoomPenalty = false;
                    Modes.Items.Refresh();
                    Show(entry, currentSection);
                }
            };
            row.Children.Add(box);
            return;
        }
        bool bmg = key.EndsWith("Bmg");
        var input = new TextBox { Text = bmg ? $"0x{value:X}" : value?.ToString() ?? "" };
        input.TextChanged += (_, _) => Changed();
        input.LostKeyboardFocus += (_, _) =>
        {
            try
            {
                object next = bmg && input.Text.StartsWith("0x", StringComparison.OrdinalIgnoreCase)
                    ? Convert.ToUInt32(input.Text, 16) : Convert.ChangeType(input.Text, type);
                if (Equals(next, value)) return;
                if (key == "Name" && entry is WorldwideGroup group)
                {
                    if (string.IsNullOrWhiteSpace(input.Text) || config.Groups.Any(g => g.Name == input.Text))
                        throw new FormatException("Enter a unique group name.");
                    foreach (var mode in config.Modes.Where(m => m.Group == group.Name)) mode.Group = input.Text;
                }
                property.SetValue(entry, next);
                value = next;
                if (key == "Name" || key == "Region")
                {
                    if (entry is WorldwideGroup) Groups.Items.Refresh();
                    else { Modes.Items.Refresh(); HeadingText.Text = ((WorldwideMode)entry).Name; }
                }
            }
            catch (Exception ex)
            {
                input.Text = value?.ToString() ?? "";
                MessageBox.Show(this, ex.Message, label);
            }
        };
        row.Children.Add(input);
    }
}
