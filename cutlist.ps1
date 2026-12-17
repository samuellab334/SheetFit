$invariant=[cultureinfo]::InvariantCulture
function Get-PdfStreams([byte[]]$Pdf) {
    $latin = [Text.Encoding]::GetEncoding(28591)
    $raw = $latin.GetString($Pdf)
    foreach ($m in [regex]::Matches($raw, '<<\s*(?:/Filter\s*/FlateDecode\s*/Length\s+(\d+)|/Length\s+(\d+)\s*/Filter\s*/FlateDecode)\s*>>\s*stream\r?\n')) {
        $length = [int]($m.Groups[1].Value + $m.Groups[2].Value)
        $offset = $m.Index + $m.Length
        if ($length -lt 7 -or $length -gt 500000 -or $offset + $length -gt $Pdf.Length) { continue }
        $stream = [IO.MemoryStream]::new($Pdf,$offset+2,$length-6)
        $deflate = [IO.Compression.DeflateStream]::new($stream,[IO.Compression.CompressionMode]::Decompress)
        try {
            $output = [IO.MemoryStream]::new()
            $buffer = New-Object byte[] 8192
            while (($read = $deflate.Read($buffer,0,$buffer.Length)) -gt 0) {
                if ($output.Length + $read -gt 2000000) { throw 'PDF content stream is too large.' }
                $output.Write($buffer,0,$read)
            }
            $content = $latin.GetString($output.ToArray())
        } finally { $deflate.Dispose(); $stream.Dispose() }
        $content
    }
}

function Get-CutListRows([byte[]]$Pdf) {
    $rows=@{};$expected=$null
    $fields = @{'Part Number'='part'; 'Raw Material'='thick'; 'Material'='material'; 'Total Qty'='qty'}
    $columns = @()
    foreach ($content in Get-PdfStreams $Pdf) {
        $lines = [ordered]@{}
        foreach ($cell in [regex]::Matches($content,'(?s)1 0 0 1 ([\d.]+) ([\d.]+) Tm(?:(?!\bET\b).)*?\[(.*?)\]\s*TJ')) {
            $x = [double]::Parse($cell.Groups[1].Value,$invariant)
            $y = $cell.Groups[2].Value
            $value = (-join @([regex]::Matches($cell.Groups[3].Value,'\(((?:\\.|[^\\()])*)\)') | ForEach-Object {
                $_.Groups[1].Value -replace '\\([()\\])','$1'
            })).Trim()
            if ($value -match 'Unique Parts:\s*(\d+)') { $expected = [int]$Matches[1] }
            if (!$lines.Contains($y)) { $lines[$y] = [Collections.Generic.List[object]]::new() }
            $lines[$y].Add([pscustomobject]@{X=$x; Text=$value})
        }
        foreach ($cells in $lines.Values) {
            $headings = @($cells | Where-Object {$fields.ContainsKey($_.Text)} | Group-Object Text)
            if ($headings.Count -eq $fields.Count) {
                # Keep optional headings as boundaries, and reuse these columns on continuation pages.
                $columns = @($cells | Sort-Object X -Descending)
                continue
            }
            $line = @{}
            foreach ($cell in $cells) {
                foreach ($column in $columns) {
                    if ($cell.X -lt $column.X) { continue }
                    $field = $fields[$column.Text]
                    if ($field) { $line[$field] = $cell.Text }
                    break
                }
            }
            if ($line.part -cnotmatch '^[A-Za-z0-9][A-Za-z0-9_-]{0,79}$' -or
                $line.thick -notmatch '^(\d+(?:\.\d+)?)\s*mm$' -or
                $line.qty -notmatch '^\d{1,4}$' -or !$line.material) { continue }
            $thick = [double]::Parse(($line.thick -replace '\s*mm$',''),$invariant)
            $qty = [int]$line.qty
            if ($qty -lt 1 -or $qty -gt 2000 -or $thick -le 0 -or $rows.ContainsKey($line.part)) {
                throw 'The cut list has a duplicate part or invalid quantity or thickness.'
            }
            $rows[$line.part] = [pscustomobject]@{Part=$line.part; Thickness=$thick; Material=$line.material; Quantity=$qty}
        }
    }
    if (!$expected -or $rows.Count -ne $expected) { throw 'The sheet-metal PDF layout is unsupported or some cut-list rows could not be read.' }
    return @($rows.Values)
}

function Get-LengthRows([byte[]]$Pdf) {
    foreach ($content in Get-PdfStreams $Pdf) {
        $lines=@{};$header=@{}
        foreach ($cell in [regex]::Matches($content,'(?s)(?:^|\bBT\s+)(?:(?!\bET\b|\bTm\b).)*?\b0 [\d.]+ -[\d.]+ 0 ([\d.]+) ([\d.]+) Tm(?:(?!\bET\b|\bTm\b).)*?(\[(?:[^\]]|\\\])*\]\s*TJ|\((?:\\.|[^\\()])*\)\s*Tj)')) {
            $x=$cell.Groups[1].Value
            $y=[double]::Parse($cell.Groups[2].Value,$invariant)
            $value=(-join @([regex]::Matches($cell.Groups[3].Value,'\(((?:\\.|[^\\()])*)\)') | ForEach-Object {
                $_.Groups[1].Value -replace '\\([()\\])','$1'
            })).Trim()
            $col=if($y -ge 25 -and $y -le 58){'item'}elseif($y -ge 80 -and $y -le 115){'part'}elseif($y -ge 150 -and $y -le 180){'profile'}elseif($y -ge 215 -and $y -le 260){'material'}elseif($y -ge 282 -and $y -le 325){'length'}elseif($y -ge 340 -and $y -le 395){'qty'}
            if(!$col){continue}
            if(!$lines.ContainsKey($x)){$lines[$x]=@{}}
            $lines[$x][$col]=$value
            $col=$null
        }
        $found=@($lines.Values | Where-Object {$_.profile -eq 'RawMaterial' -and $_.qty -eq 'Quantity' -and $_.length -eq 'Length'})
        if(!$found.Count){continue}
        $items=@{}
        foreach($row in $lines.Values){
            if($row.item -notmatch '^\d+$'){continue}
            if($row.part -notmatch '^[A-Z0-9_-]+$' -or !$row.profile -or !$row.material -or
               $row.length -notmatch '^(\d+(?:\.\d+)?)\s*mm$' -or $row.qty -notmatch '^[1-9]\d{0,2}$'){
                throw 'A structural length row could not be read. Check the assembly cut list.'
            }
            $item=[int]$row.item
            if($items.ContainsKey($item)){throw 'Duplicate item number in assembly length cut list.'}
            $items[$item]=[pscustomobject]@{Profile=$row.profile;Material=$row.material;
                Length=[double]::Parse(($row.length -replace '\s*mm$',''),$invariant);Quantity=[int]$row.qty}
        }
        for($item=1;$item -le $items.Count;$item++){
            if(!$items.ContainsKey($item)){throw 'A numbered item is missing from the assembly length cut list.'}
            $items[$item]
        }
    }
}
function Get-LengthOrders($Package,[bool]$Zip) {
    $rows=@(foreach($drawing in $Package.Assembly){
        if($drawing.Length -gt 12000000){throw 'An assembly drawing exceeds the PDF size limit.'}
        if($Zip){$stream=$drawing.Open();try{$memory=[IO.MemoryStream]::new();$stream.CopyTo($memory);$bytes=$memory.ToArray()}finally{$stream.Dispose()}}
        else {$bytes=[IO.File]::ReadAllBytes($drawing.FullName)}
        Get-LengthRows $bytes
    })
    foreach($group in $rows | Group-Object Profile,Material | Sort-Object Name){
        $part=$group.Group[0]
        $stock=if($part.Material -match '^Alumini?um\b'){6500}elseif($part.Material -match '\bsteel\b'){8000}else{0}
        $offcuts=[Collections.Generic.List[double]]::new()
        $qty=0
        foreach($cut in $group.Group | Sort-Object Length -Descending){
            $qty+=$cut.Quantity
            if($cut.Length -le 0 -or $cut.Length -gt $stock){$offcuts.Clear();$stock=0;continue}
            for($q=0;$q -lt $cut.Quantity;$q++){
                $i=0
                while($i -lt $offcuts.Count -and $offcuts[$i]+1e-8 -lt $cut.Length){$i++}
                if($i -eq $offcuts.Count){$offcuts.Add($stock)}
                $offcuts[$i]-=$cut.Length
            }
        }
        '{0}|{1}|{2}|{3}|{4}' -f $qty,$stock,$offcuts.Count,($part.Profile -replace '[\x00-\x1f|]',' '),($part.Material -replace '[\x00-\x1f|]',' ')
    }
}
function Read-CutPackage($Source,[bool]$Zip) {
    if ($Zip) {
        Add-Type -AssemblyName System.IO.Compression.FileSystem
        $archive = [IO.Compression.ZipFile]::OpenRead($Source)
        try {
            $lists = @($archive.Entries | Where-Object Name -like '*Sheet Metal*Order List.pdf')
            if ($lists.Count -ne 1 -or $lists[0].Length -gt 12000000) { throw 'Expected one Sheet Metal Order List PDF.' }
            $stream = $lists[0].Open()
            try { $memory = [IO.MemoryStream]::new(); $stream.CopyTo($memory); $pdf = $memory.ToArray() } finally { $stream.Dispose() }
            return @{ Rows=@(Get-CutListRows $pdf); Files=@($archive.Entries | Where-Object Name -like '*.dxf'); Archive=$archive; Assembly=@($archive.Entries | Where-Object FullName -match '(?:^|/)Assembly/[^/]+\.pdf$') }
        } catch { $archive.Dispose(); throw }
    }
    $lists = @(Get-ChildItem -LiteralPath $Source -Recurse -File -Filter '*Sheet Metal*Order List.pdf')
    if ($lists.Count -ne 1 -or $lists[0].Length -gt 12000000) { throw 'Expected one Sheet Metal Order List PDF.' }
    return @{Rows=@(Get-CutListRows ([IO.File]::ReadAllBytes($lists[0].FullName))); Files=@(Get-ChildItem -LiteralPath $Source -Recurse -File -Filter '*.dxf'); Assembly=@(Get-ChildItem -LiteralPath $Source -Recurse -File -Filter '*.pdf' | Where-Object {$_.Directory.Name -eq 'Assembly'})}
}

function Select-CutGroup($Rows) {
    Add-Type -AssemblyName System.Windows.Forms
    $groups = @($Rows | Sort-Object Thickness,Material | Group-Object Thickness,Material)
    $form = [Windows.Forms.Form]::new()
    $form.Text='Import Sheet Metal Cut List'; $form.Width=470; $form.Height=178
    $form.StartPosition='CenterScreen';$form.TopMost=$true
    $label=[Windows.Forms.Label]::new()
    $label.Text='Choose one group or import all groups separately';$label.SetBounds(16,14,410,22)
    $list=[Windows.Forms.ComboBox]::new()
    $list.DropDownStyle='DropDownList';$list.SetBounds(16,42,416,27)
    [void]$list.Items.Add("Import All ($($groups.Count) separate groups)")
    foreach ($group in $groups) {
        $part=$group.Group[0];$quantity=($group.Group | Measure-Object Quantity -Sum).Sum
        [void]$list.Items.Add(('{0:g} mm {1} ({2} DXFs, {3} pieces)' -f $part.Thickness,$part.Material,$group.Count,$quantity))
    }
    $list.SelectedIndex=0
    $ok=[Windows.Forms.Button]::new();$ok.Text='Import';$ok.DialogResult='OK';$ok.SetBounds(251,83,84,29)
    $cancel=[Windows.Forms.Button]::new();$cancel.Text='Cancel';$cancel.DialogResult='Cancel';$cancel.SetBounds(348,83,84,29)
    $form.AcceptButton=$ok;$form.CancelButton=$cancel
    $form.Controls.AddRange(@($label,$list,$ok,$cancel))
    try { if ($form.ShowDialog() -eq 'OK') { if ($list.SelectedIndex -eq 0) { return $groups }; return $groups[$list.SelectedIndex-1] } } finally { $form.Dispose() }
}

function Import-CutList($Output,[int]$Capacity,[int]$Pieces) {
    $ErrorActionPreference='Stop'
    Add-Type -AssemblyName System.Windows.Forms
    $package=$null
    $folder=$null
    try {
        $choice=[Windows.Forms.MessageBox]::Show("Yes for ZIP, No for folder.",'Import Cut List','YesNoCancel')
        if ($choice -eq 'Cancel') { return }
        $zip=$choice -eq 'Yes'
        if ($zip) {
            $dialog=[Windows.Forms.OpenFileDialog]::new();$dialog.Filter='Project ZIP (*.zip)|*.zip'
            try { if ($dialog.ShowDialog() -ne 'OK') {return};$source=$dialog.FileName } finally {$dialog.Dispose()}
        } else {
            $dialog=[Windows.Forms.FolderBrowserDialog]::new()
            try { if ($dialog.ShowDialog() -ne 'OK') {return};$source=$dialog.SelectedPath } finally {$dialog.Dispose()}
        }
        $package=Read-CutPackage $source $zip
        $groups=@(Select-CutGroup $package.Rows)
        if (!$groups.Count) {return}
        if ($groups.Count -gt 64) {throw 'This import supports up to 64 material and thickness groups.'}
        $files=@{}
        foreach ($group in $groups) {
            if ($group.Count -gt $Capacity -or ($group.Group | Measure-Object Quantity -Sum).Sum -gt $Pieces) {
                throw "Group $($group.Name) exceeds the part or quantity limit."
            }
            foreach ($row in $group.Group) {
                $found=@($package.Files | Where-Object Name -eq ($row.Part+'.dxf'))
                if ($found.Count -ne 1) {throw "Expected one DXF for $($row.Part); found $($found.Count)."}
                if ($found[0].Length -le 0 -or $found[0].Length -gt 16000000) {throw "Unsupported DXF size for $($row.Part)."}
                $files[$row.Part]=$found[0]
            }
        }
        $folder=$Output+'.parts'
        [void][IO.Directory]::CreateDirectory($folder)
        $manifest=@([string]$groups.Count)
        foreach ($group in $groups) {
            $part=$group.Group[0]
            $material = if ($part.Material -match '^Alumini?um\b') { 'A' }
                        elseif ($part.Material -match '^Form[- ]?Ply\b') { 'P' }
                        elseif ($part.Material -match '\bsteel\b') { 'S' } else { 'X' }
            $label=$part.Material -replace '[\x00-\x1f|]',' '
            $manifest+=('{0}|{1}|{2}|{3}' -f $group.Count,$part.Thickness.ToString($invariant),$material,$label)
            foreach ($row in $group.Group) {
                $file=$files[$row.Part]
                $path=[IO.Path]::ChangeExtension($file.FullName,'pdf')
                $pdf=if($zip){$package.Archive.GetEntry($path)}else{Get-Item -LiteralPath $path -ErrorAction Ignore}
                foreach($item in @($file,$pdf)){
                    if(!$item -or ($item -eq $pdf -and $item.Length -gt 4000000)){continue}
                    $dest=Join-Path $folder $item.Name
                    if($zip){[IO.Compression.ZipFileExtensions]::ExtractToFile($item,$dest)}
                    else{[IO.File]::Copy($item.FullName,$dest)}
                }
                $manifest+=('{0}|{1}' -f $row.Quantity,$row.Part)
            }
        }
        $lengthOrders=@(Get-LengthOrders $package $zip)
        $manifest+=("L|"+$lengthOrders.Count)
        $manifest+=$lengthOrders
        [IO.File]::WriteAllLines($Output,$manifest,[Text.Encoding]::ASCII)
    } catch {
        if ($folder -and [IO.Directory]::Exists($folder)) { [IO.Directory]::Delete($folder,$true) }
        [IO.File]::WriteAllText($Output,'')
        [void][Windows.Forms.MessageBox]::Show($_.Exception.Message,'Cut List Import')
    } finally { if ($package -and $package.Archive) {$package.Archive.Dispose()} }
}
